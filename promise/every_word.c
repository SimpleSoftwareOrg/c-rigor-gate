#include "every_word.h"

#include "refusal.h"
#include "source_lex.h"

#include <string.h>

enum { GROUPS_MAX = 1024 };

/* A pair of brackets that is still open. `begins`: the next word is the first one of an element. `named`: an element with a name stands
 * before this place. `late`: the first value without a name after such an element. A `;` shows that the braces hold no list. */
typedef struct {
    bool braces;
    bool begins;
    bool named;
    bool has_late;
    bool statements;
    src_tok_t late;
} group_t;

typedef struct {
    src_lex_t lex;
    src_tok_t before;
    src_tok_t token;
    const promised_names_t *names;
    uint32_t depth;
    bool defined[2U * PROMISE_MAX_PROMISES];
} reader_t;

static group_t g_groups[GROUPS_MAX];
static reader_t g_reader;

static bool is_word(const src_tok_t *token, const char *word)
{
    return token->kind != SRC_TOK_EOF && src_lex_tok_equals(&g_reader.lex, token, word);
}

static void refuse(const src_tok_t *token, promise_refusal_kind_t kind, const char *name)
{
    promise_refusal_place_t place = {0U, token->off};
    promise_refuse(kind, &place, src_lex_file(token->file_id), token->line, name);
}

/* The word after the present one, past every directive. */
static src_tok_t word_after(void)
{
    src_lex_t ahead = g_reader.lex;
    src_tok_t token = {.kind = SRC_TOK_EOF};
    do {
        if (!src_lex_next(&ahead, &token)) {
            token.kind = SRC_TOK_EOF;
        }
    } while (token.kind == SRC_TOK_DIRECTIVE);
    return token;
}

/* `.name`, `[index]` and the old form `name:`. */
static bool is_named(void)
{
    if (is_word(&g_reader.token, ".") || is_word(&g_reader.token, "[")) {
        return true;
    }
    src_tok_t next = word_after();
    return g_reader.token.kind == SRC_TOK_IDENT && is_word(&next, ":");
}

static void begin_element(group_t *group)
{
    group->begins = false;
    if (is_named()) {
        group->named = true;
    } else if (group->named && !group->has_late) {
        group->has_late = true;
        group->late = g_reader.token;
    }
}

static bool open_group(const char **error)
{
    if (g_reader.depth >= (uint32_t)GROUPS_MAX) {
        *error = "brackets are nested too deeply";
        return false;
    }
    bool braces = is_word(&g_reader.token, "{");
    g_groups[g_reader.depth++] = (group_t){.braces = braces, .begins = braces};
    return true;
}

static void close_group(void)
{
    const group_t *group = &g_groups[--g_reader.depth];
    if (group->has_late && !group->statements) {
        refuse(&group->late, REFUSE_VALUE_AFTER_NAME, NULL);
    }
}

static bool read_sign(const char **error)
{
    if (is_word(&g_reader.token, "{") || is_word(&g_reader.token, "(") || is_word(&g_reader.token, "[")) {
        return open_group(error);
    }
    if (g_reader.depth == 0U) {
        return true;
    }
    group_t *group = &g_groups[g_reader.depth - 1U];
    if (is_word(&g_reader.token, "}") || is_word(&g_reader.token, ")") || is_word(&g_reader.token, "]")) {
        close_group();
    } else if (is_word(&g_reader.token, ",")) {
        group->begins = group->braces;
    } else if (is_word(&g_reader.token, ";")) {
        group->statements = true;
    }
    return true;
}

static bool ends_with(const char *word, size_t length, const char *ending)
{
    return length == strlen(ending) && memcmp(word, ending, length) == 0;
}

bool every_word_is_struct_of(const char *name, const char *word, size_t length)
{
    size_t head = strlen(name);
    return length > head && memcmp(word, name, head) == 0 &&
           (ends_with(word + head, length - head, "_given") || ends_with(word + head, length - head, "_got"));
}

/* `struct NAME_given`, with one definition outside of all brackets. */
static void check_struct_word(uint32_t place)
{
    src_tok_t next = word_after();
    bool tag = is_word(&g_reader.before, "struct");
    bool defines = is_word(&next, "{");
    if (!tag || (defines && (g_reader.depth > 0U || g_reader.defined[place]))) {
        refuse(&g_reader.token, REFUSE_STRUCT_NAME, NULL);
    }
    g_reader.defined[place] = g_reader.defined[place] || defines;
}

static void read_name(void)
{
    const char *word = g_reader.lex.text + g_reader.token.off;
    if (is_word(&g_reader.token, "_Atomic")) {
        refuse(&g_reader.token, REFUSE_ATOMIC, NULL);
    }
    for (uint32_t idx = 0U; idx < g_reader.names->count; idx++) {
        const char *name = g_reader.names->items[idx];
        if (every_word_is_struct_of(name, word, g_reader.token.len)) {
            check_struct_word(2U * idx + (word[g_reader.token.len - 1U] == 'n' ? 0U : 1U));
        }
    }
}

static bool read_word(const char **error)
{
    bool closes = is_word(&g_reader.token, "}");
    if (g_reader.depth > 0U && g_groups[g_reader.depth - 1U].begins && !closes) {
        begin_element(&g_groups[g_reader.depth - 1U]);
    }
    if (g_reader.token.kind == SRC_TOK_IDENT) {
        read_name();
    }
    return g_reader.token.kind != SRC_TOK_PUNCT || read_sign(error);
}

bool every_word_check(const char *text, size_t length, const char *shown_path, const promised_names_t *names, const char **error)
{
    memset(&g_reader, 0, sizeof g_reader);
    src_lex_init(&g_reader.lex, text, length, shown_path);
    g_reader.lex.headers = true;
    g_reader.names = names;
    g_reader.before.kind = SRC_TOK_EOF;
    while (src_lex_next(&g_reader.lex, &g_reader.token)) {
        if (g_reader.token.kind == SRC_TOK_EOF || promise_refusal()->active) {
            return true;
        }
        if (g_reader.token.kind == SRC_TOK_DIRECTIVE) {
            continue;
        }
        if (!read_word(error)) {
            return false;
        }
        g_reader.before = g_reader.token;
    }
    *error = g_reader.lex.error != NULL ? g_reader.lex.error : "cannot read the text";
    return false;
}
