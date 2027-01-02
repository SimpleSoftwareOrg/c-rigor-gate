#include "agree_tokens.h"

#include "escapes.h"
#include "refusal.h"
#include "source_lex.h"
#include "two_texts.h"

#include <string.h>

enum { BRACE_DEPTH_MAX = 256 };

typedef enum {
    TAG_NONE = 0,
    TAG_OPEN,
    TAG_NAMED
} tag_state_t;

typedef struct {
    src_lex_t lex;
    src_tok_t token;
    src_tok_t before;
    bool record_body[BRACE_DEPTH_MAX];
    uint32_t group[BRACE_DEPTH_MAX];
    uint32_t braces;
    tag_state_t tag;
    uint32_t tag_group;
    const char *error;
} reader_t;

typedef struct {
    src_lex_t lex;
    src_tok_t token;
} operand_t;

static bool is_word(const src_lex_t *lex, const src_tok_t *token, const char *word)
{
    return token->kind != SRC_TOK_EOF && src_lex_tok_equals(lex, token, word);
}

static bool is_any(const src_lex_t *lex, const src_tok_t *token, const char *const *words)
{
    for (size_t idx = 0U; words[idx] != NULL; idx++) {
        if (is_word(lex, token, words[idx])) {
            return true;
        }
    }
    return false;
}

static void refuse_token(const src_tok_t *token, promise_refusal_kind_t kind)
{
    promise_refusal_place_t place = {0U, token->off};
    promise_refuse(kind, &place, src_lex_file(token->file_id), token->line, NULL);
}

static bool touches(const src_tok_t *left, const src_tok_t *right)
{
    return left->off + left->len == right->off;
}

static bool operand_next(operand_t *operand)
{
    return src_lex_next(&operand->lex, &operand->token) && operand->token.kind != SRC_TOK_EOF &&
           operand->token.kind != SRC_TOK_DIRECTIVE;
}

static bool operand_is(const operand_t *operand, const char *word)
{
    return is_word(&operand->lex, &operand->token, word);
}

static bool skip_index(operand_t *operand)
{
    uint32_t depth = 1U;
    while (depth > 0U) {
        if (!operand_next(operand)) {
            return false;
        }
        if (operand_is(operand, "[")) {
            depth++;
        } else if (operand_is(operand, "]")) {
            depth--;
        }
    }
    return operand_next(operand);
}

static bool skip_parameters(operand_t *operand)
{
    uint32_t depth = 1U;
    while (depth > 0U) {
        if (!operand_next(operand)) {
            return false;
        }
        if (operand_is(operand, "(")) {
            depth++;
        } else if (operand_is(operand, ")")) {
            depth--;
        }
    }
    return operand_next(operand);
}

static bool member_sign(const operand_t *operand)
{
    return operand_is(operand, ".");
}

static bool arrow_sign(operand_t *operand)
{
    if (!operand_is(operand, "-")) {
        return false;
    }
    operand_t ahead = *operand;
    if (!operand_next(&ahead) || !operand_is(&ahead, ">") || !touches(&operand->token, &ahead.token)) {
        return false;
    }
    *operand = ahead;
    return true;
}

static bool plain_name(const operand_t *operand)
{
    static const char *const words[] = {"sizeof", "_Alignof", "_Generic", "__extension__", "__func__", NULL};
    return operand->token.kind == SRC_TOK_IDENT && !is_any(&operand->lex, &operand->token, words) &&
           !(operand->token.len > 10U && memcmp(operand->lex.text + operand->token.off, "__builtin_", 10U) == 0);
}

/* After a name or a closed group: members and elements of it. */
static bool read_tail(operand_t *operand)
{
    for (;;) {
        if (operand_is(operand, "[")) {
            if (!skip_index(operand)) {
                return false;
            }
        } else if (member_sign(operand) || arrow_sign(operand)) {
            if (!operand_next(operand) || operand->token.kind != SRC_TOK_IDENT || !operand_next(operand)) {
                return false;
            }
        } else {
            return true;
        }
    }
}

static bool read_group(operand_t *operand, uint32_t depth);

/* `(*)` and `(*)[3]` or `(*)(int)` after the name of a type. */
static bool read_abstract(operand_t *operand)
{
    static const char *const qualifiers[] = {"const", "volatile", NULL};
    if (!operand_next(operand) || !operand_is(operand, "*")) {
        return false;
    }
    while (operand_is(operand, "*") || is_any(&operand->lex, &operand->token, qualifiers)) {
        if (!operand_next(operand)) {
            return false;
        }
    }
    if (operand_is(operand, "[") && !skip_index(operand)) {
        return false;
    }
    if (!operand_is(operand, ")") || !operand_next(operand)) {
        return false;
    }
    if (operand_is(operand, "(") && !skip_parameters(operand)) {
        return false;
    }
    return !operand_is(operand, "[") || skip_index(operand);
}

/* The names of a type (`unsigned long`, `const struct item`), or one name of an object, and the stars of a pointer type. */
static bool read_names(operand_t *operand)
{
    while (plain_name(operand)) {
        if (!operand_next(operand)) {
            return false;
        }
    }
    while (operand_is(operand, "*")) {
        if (!operand_next(operand)) {
            return false;
        }
        static const char *const qualifiers[] = {"const", "volatile", NULL};
        while (is_any(&operand->lex, &operand->token, qualifiers)) {
            if (!operand_next(operand)) {
                return false;
            }
        }
    }
    return !operand_is(operand, "(") || read_abstract(operand);
}

static bool read_primary(operand_t *operand, uint32_t depth)
{
    while (operand_is(operand, "*")) {
        if (!operand_next(operand)) {
            return false;
        }
    }
    if (operand_is(operand, "(")) {
        return read_group(operand, depth + 1U) && read_tail(operand);
    }
    if (!plain_name(operand)) {
        return false;
    }
    if (depth > 0U) {
        return read_names(operand) && read_tail(operand);
    }
    return operand_next(operand) && read_tail(operand);
}

static bool read_group(operand_t *operand, uint32_t depth)
{
    if (depth > 32U || !operand_next(operand) || !read_primary(operand, depth)) {
        return false;
    }
    return operand_is(operand, ")") && operand_next(operand);
}

/* What may not follow a whole operand: it would belong to it. */
static bool operand_ends(operand_t *operand)
{
    if (operand_is(operand, "(") || operand_is(operand, "{")) {
        return false;
    }
    if (!operand_is(operand, "+") && !operand_is(operand, "-")) {
        return true;
    }
    operand_t ahead = *operand;
    if (!operand_next(&ahead)) {
        return false;
    }
    return !(operand->lex.text[operand->token.off] == ahead.lex.text[ahead.token.off] &&
             touches(&operand->token, &ahead.token));
}

static bool operand_plain(const src_lex_t *lex, const src_tok_t *word)
{
    operand_t operand;
    memset(&operand, 0, sizeof operand);
    operand.lex = *lex;
    operand.token = *word;
    return operand_next(&operand) && read_primary(&operand, 0U) && operand_ends(&operand);
}

static bool digraph(const reader_t *reader)
{
    static const char *const pairs[] = {"<%", "%>", "<:", ":>", "%:"};
    if (reader->before.kind != SRC_TOK_PUNCT || reader->token.kind != SRC_TOK_PUNCT ||
        !touches(&reader->before, &reader->token)) {
        return false;
    }
    for (size_t idx = 0U; idx < sizeof pairs / sizeof pairs[0]; idx++) {
        if (memcmp(reader->lex.text + reader->before.off, pairs[idx], 2U) == 0) {
            return true;
        }
    }
    return false;
}

static bool open_brace(reader_t *reader)
{
    if (reader->braces + 1U >= (uint32_t)BRACE_DEPTH_MAX) {
        reader->error = "braces are nested too deeply";
        return false;
    }
    reader->braces++;
    reader->record_body[reader->braces] = reader->tag != TAG_NONE && reader->group[reader->braces - 1U] == reader->tag_group;
    reader->group[reader->braces] = 0U;
    reader->tag = TAG_NONE;
    return true;
}

static bool read_group_sign(reader_t *reader)
{
    if (is_word(&reader->lex, &reader->token, "{")) {
        return open_brace(reader);
    }
    if (is_word(&reader->lex, &reader->token, "}") && reader->braces > 0U) {
        reader->braces--;
        reader->tag = TAG_NONE;
    }
    static const char *const opens[] = {"(", "[", NULL};
    static const char *const closes[] = {")", "]", NULL};
    uint32_t *group = &reader->group[reader->braces];
    if (is_any(&reader->lex, &reader->token, opens)) {
        (*group)++;
    } else if (is_any(&reader->lex, &reader->token, closes) && *group > 0U) {
        (*group)--;
    }
    return true;
}

/* `struct`, then attributes and one name, then `{`: the body of a record. */
static void read_tag(reader_t *reader)
{
    static const char *const tags[] = {"struct", "union", NULL};
    if (is_any(&reader->lex, &reader->token, tags)) {
        reader->tag = TAG_OPEN;
        reader->tag_group = reader->group[reader->braces];
        return;
    }
    if (reader->tag == TAG_NONE || reader->group[reader->braces] != reader->tag_group) {
        return;
    }
    if (reader->token.kind == SRC_TOK_IDENT) {
        bool attribute = is_word(&reader->lex, &reader->token, "__attribute__") ||
                         is_word(&reader->lex, &reader->token, "__attribute");
        if (!attribute) {
            reader->tag = reader->tag == TAG_NAMED ? TAG_NONE : TAG_NAMED;
        }
    } else if (!is_word(&reader->lex, &reader->token, ")") && !is_word(&reader->lex, &reader->token, "{")) {
        reader->tag = TAG_NONE;
    }
}

/* `int cells[static 4]`, also with a qualifier first. */
static bool static_size(const reader_t *reader)
{
    static const char *const qualifiers[] = {"const", "volatile", "restrict", NULL};
    operand_t operand = {reader->lex, reader->token};
    bool more = operand_next(&operand);
    while (more && is_any(&operand.lex, &operand.token, qualifiers)) {
        more = operand_next(&operand);
    }
    return more && operand_is(&operand, "static");
}

/* `[1 ... 3]` and `case 1 ... 3:`. Before a `)` the three dots end the parameters of a function. */
static bool range(const reader_t *reader)
{
    if (!is_word(&reader->lex, &reader->before, ".") || !is_word(&reader->lex, &reader->token, ".") ||
        !touches(&reader->before, &reader->token)) {
        return false;
    }
    operand_t operand = {reader->lex, reader->token};
    return operand_next(&operand) && !operand_is(&operand, ".") && !operand_is(&operand, ")");
}

static void check_sign(const reader_t *reader)
{
    if (range(reader)) {
        refuse_token(&reader->token, REFUSE_RANGE);
        return;
    }
    if (digraph(reader)) {
        refuse_token(&reader->before, REFUSE_DIGRAPH);
        return;
    }
    if (is_word(&reader->lex, &reader->before, "[") && is_word(&reader->lex, &reader->token, "[")) {
        refuse_token(&reader->token, REFUSE_ATTRIBUTE);
    }
    if (is_word(&reader->lex, &reader->token, "[") && static_size(reader)) {
        refuse_token(&reader->token, REFUSE_ARRAY_PARAMETER);
    }
    if (reader->braces > 0U && reader->record_body[reader->braces] && reader->group[reader->braces] == 0U &&
        is_word(&reader->lex, &reader->token, ":")) {
        refuse_token(&reader->token, REFUSE_BIT_FIELD);
    }
}

static void check_word(const reader_t *reader)
{
    if (is_word(&reader->lex, &reader->token, "_Generic")) {
        refuse_token(&reader->token, REFUSE_GENERIC);
    }
    if (is_word(&reader->lex, &reader->token, "sizeof") && !operand_plain(&reader->lex, &reader->token)) {
        refuse_token(&reader->token, REFUSE_SIZEOF);
    }
    static const char *const words[] = {"_Alignof", "__alignof", "__alignof__", NULL};
    if (is_any(&reader->lex, &reader->token, words) && !operand_plain(&reader->lex, &reader->token)) {
        refuse_token(&reader->token, REFUSE_ALIGNOF);
    }
}

static void check_literal(const reader_t *reader)
{
    const char *text = reader->lex.text + reader->token.off;
    bool utf8 = reader->token.len > 2U && text[0] == 'u' && text[1] == '8';
    bool wide_character = reader->token.len > 2U && text[0] == 'U' && text[1] == '\'';
    if (utf8 || wide_character) {
        refuse_token(&reader->token, REFUSE_LITERAL_PREFIX);
    }
    if (!escapes_plain(text, reader->token.len)) {
        refuse_token(&reader->token, REFUSE_ESCAPE);
    }
}

/* No text has this line but one that the build marked: what it says holds for the whole text. */
static void check_directive(const reader_t *reader)
{
    static const char begin[] = "#pragma";
    const char *text = reader->lex.text + reader->token.off;
    size_t begins = sizeof begin - 1U;
    if (reader->token.len > begins && memcmp(text, begin, begins) == 0 && two_texts_words(text + begins, reader->token.len - begins)) {
        two_texts_refuse(reader->lex.text, reader->lex.length, reader->token.off, src_lex_file(reader->token.file_id));
    }
}

static bool read_sign(reader_t *reader)
{
    check_sign(reader);
    if (is_word(&reader->lex, &reader->token, "{")) {
        return read_group_sign(reader);
    }
    if (!read_group_sign(reader)) {
        return false;
    }
    read_tag(reader);
    return true;
}

static bool read_token(reader_t *reader)
{
    if (reader->token.kind == SRC_TOK_STRING || reader->token.kind == SRC_TOK_CHAR) {
        check_literal(reader);
    } else if (reader->token.kind == SRC_TOK_IDENT) {
        check_word(reader);
        read_tag(reader);
    } else if (reader->token.kind == SRC_TOK_DIRECTIVE) {
        check_directive(reader);
    } else if (reader->token.kind == SRC_TOK_PUNCT) {
        return read_sign(reader);
    }
    return true;
}

bool promise_agree_tokens(const char *text, size_t length, const char *shown_path, const char **error)
{
    static reader_t reader;
    memset(&reader, 0, sizeof reader);
    src_lex_init(&reader.lex, text, length, shown_path);
    reader.token.kind = SRC_TOK_EOF;
    for (;;) {
        reader.before = reader.token;
        if (!src_lex_next(&reader.lex, &reader.token)) {
            *error = reader.lex.error != NULL ? reader.lex.error : "cannot read the text";
            return false;
        }
        if (reader.token.kind == SRC_TOK_EOF || promise_refusal()->active) {
            return true;
        }
        if (!read_token(&reader)) {
            *error = reader.error;
            return false;
        }
    }
}
