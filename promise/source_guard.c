#include "source_guard.h"
#include "limits.h"
#include "source_lex.h"
#include "source_members.h"
#include "source_words.h"
#include "two_texts.h"
#include <stdio.h>
#include <string.h>
typedef struct {
    const char *text;
    size_t length;
} word_source_t;
typedef struct {
    bool saw_long;
    bool saw_double;
    src_lex_t statement;
    uint32_t brackets;
    size_t bracket_end;
    source_members_t members;
} type_words_t;
static char g_guard_error[PROMISE_PATH_MAX + 256U];
static char g_token_name[PROMISE_NAME_MAX];
static char g_pragma_body[PROMISE_REASON_MAX];
static char g_weak_message[64];
static bool g_collecting;
static bool g_token_exempt;
static promise_guard_visit_fn g_guard_visit;
static void *g_guard_visit_ctx;
static const binding_names_t *g_guard_names;
static const src_lex_t *g_statement;
static void make_error(const src_lex_t *lex, const src_tok_t *tok, const char *what, const char *name)
{
    const char *file = src_lex_file(tok->file_id);
    if (name != NULL && name[0] != '\0') {
        (void)snprintf(g_guard_error, sizeof g_guard_error, "source %s:%u: %s: %s", file, tok->line, what, name);
    } else {
        (void)snprintf(g_guard_error, sizeof g_guard_error, "source %s:%u: %s", file, tok->line, what);
    }
    (void)lex;
}
static bool record_refusal(const src_lex_t *lex, const src_tok_t *tok, const char **error)
{
    if (g_collecting && g_token_exempt) {
        return true;
    }
    if (g_collecting && g_guard_visit != NULL) {
        if (!g_guard_visit(g_guard_visit_ctx, tok->off, tok->line, src_lex_file(tok->file_id))) {
            *error = g_guard_error;
            return false;
        }
        return true;
    }
    *error = g_guard_error;
    (void)lex;
    return false;
}
static bool binding_allowed(const src_lex_t *lex, const src_tok_t *tok, binding_t binding, const char **error)
{
    if (binding == BINDING_OTHER) {
        return true;
    }
    make_error(lex, tok, binding == BINDING_PROMISED ? "a construct can bind the name of a promised function"
                                                     : "a construct that can bind a name cannot be read with certainty", NULL);
    *error = g_guard_error;
    return false;
}
static bool fail_plain(const src_lex_t *lex, const src_tok_t *tok, const char *what, const char **error)
{
    make_error(lex, tok, what, NULL);
    return record_refusal(lex, tok, error);
}
static bool fail_word(const src_lex_t *lex, const src_tok_t *tok, const char *what, const char **error)
{
    make_error(lex, tok, what, g_token_name);
    return record_refusal(lex, tok, error);
}
static void copy_token(const src_lex_t *lex, const src_tok_t *tok, char *out, size_t cap)
{
    size_t length = tok->len < cap - 1U ? tok->len : cap - 1U;
    memcpy(out, lex->text + tok->off, length);
    out[length] = '\0';
}
static size_t skip_horiz(word_source_t source, size_t pos)
{
    while (pos < source.length) {
        char chr = source.text[pos];
        if (chr == ' ' || chr == '\t' || chr == '\r' || chr == '\f' || chr == '\v') {
            pos++;
        } else if (chr == '\\' && pos + 1U < source.length && source.text[pos + 1U] == '\n') {
            pos += 2U;
        } else {
            break;
        }
    }
    return pos;
}
static bool word_char(char chr)
{
    return (chr >= 'a' && chr <= 'z') || (chr >= 'A' && chr <= 'Z') || (chr >= '0' && chr <= '9') || chr == '_';
}
static size_t read_word(word_source_t source, size_t pos, char *out, size_t cap)
{
    size_t written = 0U;
    while (pos < source.length) {
        if (source.text[pos] == '\\' && pos + 1U < source.length && source.text[pos + 1U] == '\n') {
            pos += 2U;
            continue;
        }
        char chr = source.text[pos];
        if (!word_char(chr)) {
            break;
        }
        if (written + 1U < cap) {
            out[written++] = chr;
        }
        pos++;
    }
    out[written] = '\0';
    return pos;
}
static bool unescape_char(const char *text, size_t end, size_t *pos, char *out)
{
    char chr = text[(*pos)++];
    if (chr != '\\') {
        *out = chr;
        return true;
    }
    if (*pos >= end) {
        return false;
    }
    chr = text[(*pos)++];
    if (chr != '"' && chr != '\\') {
        return false;
    }
    *out = chr;
    return true;
}
static bool unescape_string(const src_lex_t *lex, const src_tok_t *tok, char *out, size_t cap)
{
    if (tok->kind != SRC_TOK_STRING || tok->len < 2U) {
        return false;
    }
    size_t pos = tok->off + 1U;
    size_t end = tok->off + tok->len - 1U;
    size_t written = 0U;
    while (pos < end) {
        char chr;
        if (!unescape_char(lex->text, end, &pos, &chr) || written + 1U >= cap) {
            return false;
        }
        out[written++] = chr;
    }
    out[written] = '\0';
    return true;
}
static bool check_pragma_directive(const src_lex_t *lex, const src_tok_t *tok, size_t pos, const char **error)
{
    word_source_t source = {lex->text + tok->off, tok->len};
    char body_word[64];
    (void)read_word(source, skip_horiz(source, pos), body_word, sizeof body_word);
    if (promise_pragma_allowed(source.text + pos, source.length - pos) || two_texts_words(source.text + pos, source.length - pos)) {
        return true;
    }
    if (g_collecting && !binding_allowed(lex, tok, binding_of_pragma(source.text + pos, source.length - pos, g_guard_names), error)) {
        return false;
    }
    if (strcmp(body_word, "weak") == 0) {
        make_error(lex, tok, "weak is not allowed in a source", NULL);
        return record_refusal(lex, tok, error);
    }
    make_error(lex, tok, "disallowed pragma", NULL);
    return record_refusal(lex, tok, error);
}
static bool check_directive(src_lex_t *lex, const src_tok_t *tok, const char **error)
{
    word_source_t source = {lex->text + tok->off, tok->len};
    size_t pos = skip_horiz(source, 1U);
    char word[64];
    pos = read_word(source, pos, word, sizeof word);
    if (strcmp(word, "pragma") == 0) {
        return check_pragma_directive(lex, tok, pos, error);
    }
    if (strcmp(word, "weak") == 0) {
        return fail_plain(lex, tok, "weak is not allowed in a source", error);
    }
    make_error(lex, tok, "disallowed directive", word);
    return record_refusal(lex, tok, error);
}
static bool check_attribute_name(const src_lex_t *lex, const src_tok_t *tok, const char **error)
{
    copy_token(lex, tok, g_token_name, sizeof g_token_name);
    if (g_collecting && binding_attribute_word(lex->text + tok->off, tok->len) &&
        !binding_allowed(lex, tok, binding_of_attribute(lex, g_statement, g_guard_names), error)) {
        return false;
    }
    const char *weak = promise_weak_kind(lex->text + tok->off, tok->len);
    if (weak != NULL) {
        (void)snprintf(g_weak_message, sizeof g_weak_message, "%s is not allowed in a source", weak);
        make_error(lex, tok, g_weak_message, NULL);
        return record_refusal(lex, tok, error);
    }
    if (tok->kind == SRC_TOK_IDENT && promise_attribute_allowed(lex->text + tok->off, tok->len)) {
        return true;
    }
    return fail_word(lex, tok, "disallowed attribute", error);
}
static bool skip_parens(src_lex_t *lex, uint32_t depth)
{
    while (depth > 0U) {
        src_tok_t tok;
        if (!src_lex_next(lex, &tok)) {
            return false;
        }
        if (tok.kind == SRC_TOK_EOF) {
            lex->error = "unterminated attribute";
            return false;
        }
        if (src_lex_tok_equals(lex, &tok, "(")) {
            depth++;
        } else if (src_lex_tok_equals(lex, &tok, ")")) {
            depth--;
        }
    }
    return true;
}
static bool malformed_attribute(src_lex_t *lex, const src_tok_t *start, const char **error)
{
    make_error(lex, start, "malformed attribute", NULL);
    return record_refusal(lex, start, error);
}
static bool attribute_open(src_lex_t *lex, const src_tok_t *start, const char **error)
{
    src_tok_t tok;
    if (!src_lex_next(lex, &tok) || !src_lex_tok_equals(lex, &tok, "(")) {
        return malformed_attribute(lex, start, error);
    }
    if (!src_lex_next(lex, &tok) || !src_lex_tok_equals(lex, &tok, "(")) {
        return malformed_attribute(lex, start, error);
    }
    return true;
}
static bool attribute_arg(src_lex_t *lex, const src_tok_t *start, const char **error)
{
    src_lex_t peek = *lex;
    src_tok_t next;
    if (!src_lex_next(&peek, &next)) {
        *lex = peek;
        return malformed_attribute(lex, start, error);
    }
    if (!src_lex_tok_equals(&peek, &next, "(")) {
        return true;
    }
    *lex = peek;
    if (!skip_parens(lex, 1U)) {
        return malformed_attribute(lex, start, error);
    }
    return true;
}
static bool attribute_close(src_lex_t *lex, const src_tok_t *start, const char **error)
{
    src_tok_t tok;
    if (!src_lex_next(lex, &tok) || !src_lex_tok_equals(lex, &tok, ")")) {
        return malformed_attribute(lex, start, error);
    }
    return true;
}
static bool check_attribute(src_lex_t *lex, const src_tok_t *start, const char **error)
{
    if (!attribute_open(lex, start, error)) {
        return false;
    }
    for (;;) {
        src_tok_t tok;
        if (!src_lex_next(lex, &tok)) {
            return malformed_attribute(lex, start, error);
        }
        if (src_lex_tok_equals(lex, &tok, ")")) {
            return attribute_close(lex, start, error);
        }
        if (src_lex_tok_equals(lex, &tok, ",")) {
            continue;
        }
        if (!check_attribute_name(lex, &tok, error) || !attribute_arg(lex, start, error)) {
            return false;
        }
    }
}
static bool check_pragma_operator(src_lex_t *lex, const src_tok_t *start, const char **error)
{
    src_tok_t lparen;
    src_tok_t text;
    src_tok_t rparen;
    bool readable = src_lex_next(lex, &lparen) && src_lex_next(lex, &text) && src_lex_next(lex, &rparen) &&
                    src_lex_tok_equals(lex, &lparen, "(") && src_lex_tok_equals(lex, &rparen, ")") &&
                    unescape_string(lex, &text, g_pragma_body, sizeof g_pragma_body);
    bool valid = readable && promise_pragma_allowed(g_pragma_body, strlen(g_pragma_body));
    if (!valid && g_collecting) {
        binding_t binding = readable ? binding_of_pragma(g_pragma_body, strlen(g_pragma_body), g_guard_names) : BINDING_UNREADABLE;
        if (!binding_allowed(lex, start, binding, error)) {
            return false;
        }
    }
    if (!valid) {
        return fail_plain(lex, start, "disallowed _Pragma", error);
    }
    return true;
}
static bool check_ident_word(src_lex_t *lex, const src_tok_t *tok, const char **error)
{
    const char *name = lex->text + tok->off;
    size_t length = tok->len;
    copy_token(lex, tok, g_token_name, sizeof g_token_name);
    const char *weak = promise_weak_kind(name, length);
    if (weak != NULL) {
        (void)snprintf(g_weak_message, sizeof g_weak_message, "%s is not allowed in a source", weak);
        if (!fail_plain(lex, tok, g_weak_message, error)) {
            return false;
        }
        return true;
    }
    if (promise_bad_builtin(name, length)) {
        if (!fail_word(lex, tok, "disallowed built-in identifier", error)) {
            return false;
        }
        return true;
    }
    if (promise_bad_reserved(name, length)) {
        if (!fail_word(lex, tok, "disallowed reserved identifier", error)) {
            return false;
        }
        return true;
    }
    return true;
}
static bool reject_type_word(src_lex_t *lex, const src_tok_t *tok, const char **error)
{
    static const char *const words[] = {"restrict", "volatile", "_Atomic", "_Thread_local"};
    static const char *const messages[] = {
        "restrict is not allowed in a source", "volatile is not allowed in a source",
        "_Atomic is not allowed in a source", "_Thread_local is not allowed in a source"
    };
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        if (src_lex_tok_equals(lex, tok, words[idx])) {
            return fail_plain(lex, tok, messages[idx], error);
        }
    }
    return true;
}
static bool check_long_double(src_lex_t *lex, const src_tok_t *tok, type_words_t *state, const char **error)
{
    if (src_lex_tok_equals(lex, tok, "long")) {
        if (state->saw_double) {
            return fail_plain(lex, tok, "long double is not allowed in a source", error);
        }
        state->saw_long = true;
        return true;
    }
    if (src_lex_tok_equals(lex, tok, "double")) {
        if (state->saw_long) {
            return fail_plain(lex, tok, "long double is not allowed in a source", error);
        }
        state->saw_double = true;
        return true;
    }
    state->saw_long = false;
    state->saw_double = false;
    return true;
}
static bool check_type_word(src_lex_t *lex, const src_tok_t *tok, type_words_t *state, const char **error)
{
    if (!reject_type_word(lex, tok, error)) {
        return false;
    }
    if (src_lex_tok_equals(lex, tok, "const")) {
        return true;
    }
    return check_long_double(lex, tok, state, error);
}
/* An attribute between `[[` and `]]`, or a word that is followed by a string as only an attribute is. */
static bool bracket_binding(const src_lex_t *lex, const src_tok_t *tok, const type_words_t *state, const char **error)
{
    if (!g_collecting || !binding_attribute_word(lex->text + tok->off, tok->len)) {
        return true;
    }
    src_lex_t ahead = *lex;
    src_tok_t next;
    bool is_called = src_lex_next(&ahead, &next) && src_lex_tok_equals(&ahead, &next, "(") && src_lex_next(&ahead, &next) &&
                     next.kind == SRC_TOK_STRING;
    return (state->brackets == 0U && !is_called) ||
           binding_allowed(lex, tok, binding_of_attribute(lex, g_statement, g_guard_names), error);
}
static bool check_ident(src_lex_t *lex, const src_tok_t *tok, type_words_t *state, const char **error)
{
    if (src_lex_tok_equals(lex, tok, "asm") || src_lex_tok_equals(lex, tok, "__asm") ||
        src_lex_tok_equals(lex, tok, "__asm__")) {
        if (g_collecting && !binding_allowed(lex, tok, binding_of_asm(lex, g_statement, tok, g_guard_names), error)) {
            return false;
        }
        return fail_plain(lex, tok, "assembly construct is not allowed in a source", error);
    }
    if (src_lex_tok_equals(lex, tok, "__attribute__") || src_lex_tok_equals(lex, tok, "__attribute")) {
        state->saw_long = false;
        state->saw_double = false;
        return check_attribute(lex, tok, error);
    }
    if (src_lex_tok_equals(lex, tok, "_Pragma")) {
        state->saw_long = false;
        state->saw_double = false;
        return check_pragma_operator(lex, tok, error);
    }
    if (g_collecting && state->brackets == 0U && promise_weak_kind(lex->text + tok->off, tok->len) != NULL &&
        source_members_name(&state->members, lex)) {
        return true;
    }
    if (!bracket_binding(lex, tok, state, error) || !check_ident_word(lex, tok, error)) {
        return false;
    }
    return check_type_word(lex, tok, state, error);
}
static void follow_statement(const src_lex_t *lex, const src_tok_t *tok, type_words_t *state)
{
    if (src_lex_tok_equals(lex, tok, ";") || src_lex_tok_equals(lex, tok, "{") || src_lex_tok_equals(lex, tok, "}")) {
        state->statement = *lex;
        state->brackets = 0U;
    } else if (src_lex_tok_equals(lex, tok, "[")) {
        bool doubled = state->bracket_end == tok->off && tok->off > 0U;
        state->brackets = state->brackets > 0U || doubled ? state->brackets + 1U + (doubled && state->brackets == 0U ? 1U : 0U) : 0U;
        state->bracket_end = tok->off + tok->len;
    } else if (src_lex_tok_equals(lex, tok, "]") && state->brackets > 0U) {
        state->brackets--;
    }
}
static bool guard_token(src_lex_t *lex, const src_tok_t *tok, type_words_t *state, const char **error)
{
    if (tok->kind == SRC_TOK_DIRECTIVE) {
        state->saw_long = false;
        state->saw_double = false;
        return check_directive(lex, tok, error);
    }
    if (tok->kind == SRC_TOK_IDENT) {
        return check_ident(lex, tok, state, error);
    }
    state->saw_long = false;
    state->saw_double = false;
    return true;
}
static bool guard_scan(const char *text, size_t length, const char *shown_path, const char **error)
{
    src_lex_t lex;
    static type_words_t state;
    memset(&state, 0, sizeof state);
    src_lex_init(&lex, text, length, shown_path);
    lex.headers = g_collecting;
    state.statement = lex;
    g_statement = &state.statement;
    for (;;) {
        src_tok_t tok;
        if (!src_lex_next(&lex, &tok)) {
            *error = lex.error != NULL ? lex.error : "cannot scan source";
            return false;
        }
        if (tok.kind == SRC_TOK_EOF) {
            return true;
        }
        g_token_exempt = lex.in_sys;
        if (!guard_token(&lex, &tok, &state, error)) {
            return false;
        }
        follow_statement(&lex, &tok, &state);
        source_members_follow(&state.members, &lex, &tok);
    }
}

bool promise_source_guard_check(const char *text, size_t length, const char *shown_path, const char **error)
{
    g_collecting = false;
    g_guard_visit = NULL;
    g_guard_visit_ctx = NULL;
    return guard_scan(text, length, shown_path, error);
}

bool promise_source_guard_collect(const char *text, size_t length, const char *shown_path, const binding_names_t *names,
                                  promise_guard_visit_fn visit, void *ctx, const char **error)
{
    g_collecting = visit != NULL;
    g_guard_names = names;
    g_guard_visit = visit;
    g_guard_visit_ctx = ctx;
    bool ok = guard_scan(text, length, shown_path, error);
    g_collecting = false;
    g_guard_visit = NULL;
    g_guard_visit_ctx = NULL;
    return ok;
}
