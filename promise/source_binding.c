#include "source_binding.h"

#include "source_words.h"

#include <string.h>

enum { BINDING_TEXT_MAX = 1U << 16 };

typedef struct {
    char bytes[BINDING_TEXT_MAX];
    size_t length;
    bool readable;
    bool has_operands;
} binding_text_t;

static binding_text_t g_binding_text;

static bool letter(char chr)
{
    return (chr >= 'a' && chr <= 'z') || (chr >= 'A' && chr <= 'Z') || chr == '_';
}

static bool digit(char chr)
{
    return chr >= '0' && chr <= '9';
}

static bool word_char(char chr)
{
    return letter(chr) || digit(chr);
}

static binding_t worse(binding_t left, binding_t right)
{
    if (left == BINDING_PROMISED || right == BINDING_PROMISED) {
        return BINDING_PROMISED;
    }
    return left == BINDING_OTHER ? right : left;
}

static bool is_promised(const binding_names_t *names, const char *word, size_t length)
{
    static const char renamed[] = "ctest_original_";
    if (names->is_promised(names->ctx, word, length)) {
        return true;
    }
    if (length > 1U && word[0] == '_') {
        return names->is_promised(names->ctx, word + 1U, length - 1U);
    }
    return length >= sizeof renamed - 1U && memcmp(word, renamed, sizeof renamed - 1U) == 0;
}

static bool any_word(const char *text, size_t length, bool (*matches)(const void *, const char *, size_t), const void *ctx)
{
    size_t pos = 0U;
    while (pos < length) {
        size_t start = pos;
        while (pos < length && word_char(text[pos])) {
            pos++;
        }
        if (pos > start && matches(ctx, text + start, pos - start)) {
            return true;
        }
        pos = pos > start ? pos : pos + 1U;
    }
    return false;
}

static bool promised_word(const void *ctx, const char *word, size_t length)
{
    return is_promised((const binding_names_t *)ctx, word, length);
}

static bool word_in(const char *word, size_t length, const char *const *list)
{
    for (size_t idx = 0U; list[idx] != NULL; idx++) {
        if (strlen(list[idx]) == length && memcmp(list[idx], word, length) == 0) {
            return true;
        }
    }
    return false;
}

/* The assembler reads its directives without regard to upper and lower case. */
static bool listed_directive(const void *ctx, const char *word, size_t length)
{
    char lower[16];
    if (length >= sizeof lower) {
        return false;
    }
    for (size_t idx = 0U; idx < length; idx++) {
        lower[idx] = word[idx] >= 'A' && word[idx] <= 'Z' ? (char)(word[idx] - 'A' + 'a') : word[idx];
    }
    return word_in(lower, length, (const char *const *)ctx);
}

static bool listed_word(const void *ctx, const char *word, size_t length)
{
    return word_in(word, length, (const char *const *)ctx);
}

static void add_byte(binding_text_t *text, unsigned value)
{
    if (value == 0U || value > 255U || text->length >= sizeof text->bytes) {
        text->readable = false;
        return;
    }
    text->bytes[text->length++] = (char)value;
}

static unsigned hex_value(char chr)
{
    if (digit(chr)) {
        return (unsigned)(chr - '0');
    }
    if (chr >= 'a' && chr <= 'f') {
        return (unsigned)(chr - 'a') + 10U;
    }
    return chr >= 'A' && chr <= 'F' ? (unsigned)(chr - 'A') + 10U : 16U;
}

static size_t add_number(binding_text_t *text, const char *body, size_t pos, size_t end)
{
    bool hex = body[pos] == 'x';
    unsigned base = hex ? 16U : 8U;
    size_t start = hex ? pos + 1U : pos;
    size_t limit = hex || end - start < 3U ? end : start + 3U;
    unsigned value = 0U;
    pos = start;
    while (pos < limit && hex_value(body[pos]) < base) {
        value = value > 255U ? value : value * base + hex_value(body[pos]);
        pos++;
    }
    add_byte(text, pos > start ? value : 0U);
    return pos;
}

static size_t add_escape(binding_text_t *text, const char *body, size_t pos, size_t end)
{
    static const char marks[] = "abfnrtv\\\"'?";
    static const char values[] = "\a\b\f\n\r\t\v\\\"'?";
    if (pos >= end) {
        text->readable = false;
        return end;
    }
    if (body[pos] == 'x' || (digit(body[pos]) && body[pos] < '8')) {
        return add_number(text, body, pos, end);
    }
    const char *mark = body[pos] == '\0' ? NULL : strchr(marks, body[pos]);
    if (mark == NULL) {
        text->readable = false;
    } else {
        add_byte(text, (unsigned)(unsigned char)values[mark - marks]);
    }
    return pos + 1U;
}

static void add_string(binding_text_t *text, const src_lex_t *lex, const src_tok_t *token)
{
    const char *body = lex->text + token->off;
    if (token->len < 2U || body[0] != '"') {
        text->readable = false;
        return;
    }
    size_t end = token->len - 1U;
    size_t pos = 1U;
    while (pos < end) {
        if (body[pos] == '\\') {
            pos = add_escape(text, body, pos + 1U, end);
        } else {
            add_byte(text, (unsigned)(unsigned char)body[pos]);
            pos++;
        }
    }
}

/* The joined strings behind `(`, up to `)` or, in assembler text, the first `:`. */
static bool read_strings(src_lex_t lex, binding_text_t *text)
{
    src_tok_t token;
    text->length = 0U;
    text->readable = true;
    if (!src_lex_next(&lex, &token) || !src_lex_tok_equals(&lex, &token, "(")) {
        return false;
    }
    bool any = false;
    while (src_lex_next(&lex, &token) && token.kind == SRC_TOK_STRING) {
        add_string(text, &lex, &token);
        any = true;
    }
    text->has_operands = src_lex_tok_equals(&lex, &token, ":");
    bool ends = src_lex_tok_equals(&lex, &token, ")") || text->has_operands;
    return any && text->readable && ends && lex.error == NULL;
}

/* The end of an operand such as `%c0` or `%[value]` that starts at `pos`. */
static size_t operand_end(const char *text, size_t length, size_t pos)
{
    size_t end = pos + 1U;
    while (end < length && letter(text[end])) {
        end++;
    }
    if (end < length && text[end] == '[') {
        while (end < length && text[end] != ']') {
            end++;
        }
        return end < length ? end + 1U : end;
    }
    while (end < length && digit(text[end])) {
        end++;
    }
    return end;
}

/* An operand stands for its text: a word that touches it is only a part of a word. */
static bool operand_glued(const char *text, size_t length)
{
    for (size_t pos = 0U; pos < length; pos++) {
        if (text[pos] != '%') {
            continue;
        }
        if (pos + 1U < length && text[pos + 1U] == '%') {
            pos++;
            continue;
        }
        size_t end = operand_end(text, length, pos);
        if ((pos > 0U && word_char(text[pos - 1U])) || (end < length && word_char(text[end]))) {
            return true;
        }
        pos = end > pos + 1U ? end - 1U : pos;
    }
    return false;
}

/* Assembler text can put a name together from parts: by a macro, by an alternative `{a|b}`, by an operand. */
static bool assembler_joins(const binding_text_t *source)
{
    const char *text = source->bytes;
    size_t length = source->length;
    static const char *const joining[] = {"macro", "altmacro", "irp", "irpc", "include", "incbin", NULL};
    bool alternative = memchr(text, '{', length) != NULL && memchr(text, '|', length) != NULL;
    return alternative || memchr(text, '\\', length) != NULL || any_word(text, length, listed_directive, joining) ||
           (source->has_operands && operand_glued(text, length));
}

/* The names that the declaration itself gives or uses. */
static binding_t statement_binding(src_lex_t lex, const binding_names_t *names)
{
    src_tok_t token;
    while (src_lex_next(&lex, &token)) {
        if (token.kind == SRC_TOK_EOF || src_lex_tok_equals(&lex, &token, ";") || src_lex_tok_equals(&lex, &token, "{") ||
            src_lex_tok_equals(&lex, &token, "}")) {
            return BINDING_OTHER;
        }
        if (token.kind == SRC_TOK_IDENT && is_promised(names, lex.text + token.off, token.len)) {
            return BINDING_PROMISED;
        }
    }
    return BINDING_UNREADABLE;
}

static binding_t text_binding(const binding_text_t *text, bool readable, const binding_names_t *names)
{
    if (any_word(text->bytes, text->length, promised_word, names)) {
        return BINDING_PROMISED;
    }
    return readable ? BINDING_OTHER : BINDING_UNREADABLE;
}

static bool first_of_statement(src_lex_t statement, const src_tok_t *word)
{
    src_tok_t token;
    return src_lex_next(&statement, &token) && token.off == word->off;
}

binding_t binding_of_asm(const src_lex_t *after, const src_lex_t *statement, const src_tok_t *word, const binding_names_t *names)
{
    static const char *const qualifiers[] = {"volatile", "__volatile__", "__volatile", "inline", "__inline__", "__inline", "goto", NULL};
    src_lex_t lex = *after;
    src_lex_t ahead = lex;
    src_tok_t token;
    while (src_lex_next(&ahead, &token) && token.kind == SRC_TOK_IDENT && word_in(lex.text + token.off, token.len, qualifiers)) {
        lex = ahead;
    }
    bool readable = read_strings(lex, &g_binding_text);
    readable = readable && !assembler_joins(&g_binding_text);
    binding_t found = text_binding(&g_binding_text, readable, names);
    return first_of_statement(*statement, word) ? found : worse(found, statement_binding(*statement, names));
}

bool binding_attribute_word(const char *name, size_t length)
{
    static const char *const others[] = {"symver", "__symver__", "import_name", "__import_name__", NULL};
    return promise_weak_kind(name, length) != NULL || word_in(name, length, others);
}

binding_t binding_of_attribute(const src_lex_t *after, const src_lex_t *statement, const binding_names_t *names)
{
    src_lex_t lex = *after;
    src_tok_t token;
    binding_t found = statement_binding(*statement, names);
    if (!src_lex_next(&lex, &token) || !src_lex_tok_equals(&lex, &token, "(")) {
        return found;
    }
    bool readable = read_strings(*after, &g_binding_text) && memchr(g_binding_text.bytes, '\\', g_binding_text.length) == NULL;
    return worse(found, text_binding(&g_binding_text, readable, names));
}

binding_t binding_of_pragma(const char *text, size_t length, const binding_names_t *names)
{
    static const char *const words[] = {
        "weak", "__weak__", "alias", "__alias__", "weakref", "__weakref__", "ifunc", "__ifunc__", "symver", "redefine_extname", NULL
    };
    static const char *const many[] = {"attribute", NULL};
    if (any_word(text, length, promised_word, names)) {
        return BINDING_PROMISED;
    }
    bool binds = any_word(text, length, listed_word, words);
    bool unreadable = memchr(text, '\\', length) != NULL || any_word(text, length, listed_word, many);
    return binds && unreadable ? BINDING_UNREADABLE : BINDING_OTHER;
}
