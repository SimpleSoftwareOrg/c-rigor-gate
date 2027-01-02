/* Soundness guards: reserved prefix refusal, prove/test text equivalence, and goto ASSUME auditing. */
#define _GNU_SOURCE
#include "agree_tree.h"
#include "guard.h"
#include "hash.h"
#include "json.h"
#include "library_rules.h"
#include "promise_discover.h"
#include "sources.h"
#include "system_path.h"
#include "two_texts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define GUARD_GOTO_FN_MAX 2048U

typedef enum {
    GT_EOF = 0,
    GT_IDENT,
    GT_NUMBER,
    GT_STRING,
    GT_CHAR,
    GT_PUNCT,
    GT_OTHER_DIR
} guard_tok_kind_t;

typedef struct {
    guard_tok_kind_t kind;
    size_t off;
    size_t len;
} guard_tok_t;

typedef struct {
    const char *src;
    size_t len;
    size_t pos;
    bool at_line_start;
} guard_lex_t;

static char g_fn_names[GUARD_GOTO_FN_MAX][PROMISE_PROP_MAX];
static uint32_t g_fn_nodes[GUARD_GOTO_FN_MAX];
static bool g_fn_visited[GUARD_GOTO_FN_MAX];
static uint32_t g_fn_queue[GUARD_GOTO_FN_MAX];
static char g_guard_error[PROMISE_REASON_MAX];

enum { LAST_LINE_MAX = 192, HASH_BYTES = 65 };
static char g_text_hash[HASH_BYTES];

#define GUARD_SYS_SPANS_MAX 1024U

typedef struct {
    char path[PROMISE_PATH_MAX];
    size_t start;
    size_t end;
} guard_sys_span_t;

typedef struct {
    char path[PROMISE_PATH_MAX];
    bool flag_enter;
    bool flag_return;
    bool flag_sys;
} guard_line_dir_t;

static guard_sys_span_t g_guard_spans[GUARD_SYS_SPANS_MAX];
static const char *g_src_a;
static size_t g_len_a;
static const char *g_src_b;
static size_t g_len_b;
static const promise_sys_state_t *g_cmp_sys;

void promise_guard_set_source(const char *src, size_t len) {
    g_src_a = src;
    g_len_a = len;
    g_src_b = NULL;
    g_len_b = 0U;
    g_cmp_sys = NULL;
}

void promise_guard_set_compare_sources(const char *old_src, size_t old_len, const char *new_src, size_t new_len,
                                       const promise_sys_state_t *sys) {
    g_src_a = old_src;
    g_len_a = old_len;
    g_src_b = new_src;
    g_len_b = new_len;
    g_cmp_sys = sys;
}

static bool guard_parse_line_dir(const char *src, size_t off, size_t len, guard_line_dir_t *out) {
    memset(out, 0, sizeof *out);
    size_t i = off;
    size_t end = off + len;
    while (i < end && src[i] != '"') {
        i++;
    }
    if (i >= end) {
        return false;
    }
    i++;
    size_t plen = 0U;
    while (i < end && src[i] != '"') {
        char ch = src[i++];
        if (ch == '\\' && i < end) {
            ch = src[i++];
        }
        if (plen + 1U < PROMISE_PATH_MAX) {
            out->path[plen++] = ch;
        }
    }
    out->path[plen] = '\0';
    if (i < end && src[i] == '"') {
        i++;
    }
    while (i < end) {
        while (i < end && (src[i] == ' ' || src[i] == '\t' || src[i] == '\r' || src[i] == '\n')) {
            i++;
        }
        if (i >= end) {
            break;
        }
        if (src[i] == '1') {
            out->flag_enter = true;
        } else if (src[i] == '2') {
            out->flag_return = true;
        } else if (src[i] == '3') {
            out->flag_sys = system_path_known(out->path);
        }
        while (i < end && src[i] != ' ' && src[i] != '\t' && src[i] != '\r' && src[i] != '\n') {
            i++;
        }
    }
    return true;
}

typedef struct {
    bool active;
    size_t start;
    char path[PROMISE_PATH_MAX];
} guard_open_span_t;

/* A product file that a system header includes is no system text: the span ends before it and goes on after it. */
static bool guard_move_span(guard_open_span_t *open, const guard_line_dir_t *dir, bool system, size_t start, size_t end,
                            const promise_sys_state_t *sys, uint32_t *count, const char **error) {
    if (open->active && !system) {
        if (*count >= GUARD_SYS_SPANS_MAX) {
            *error = "too many system header spans";
            return false;
        }
        guard_sys_span_t *span = &g_guard_spans[(*count)++];
        (void)snprintf(span->path, sizeof span->path, "%s", open->path);
        span->start = open->start;
        span->end = start;
        open->active = false;
    } else if (!open->active && system && (sys == NULL || promise_sys_is_verified(sys, dir->path))) {
        open->active = true;
        open->start = end;
        (void)snprintf(open->path, sizeof open->path, "%s", dir->path);
    }
    return true;
}

static bool guard_collect_sys_spans(const char *src, size_t len, const promise_sys_state_t *sys, uint32_t *out_count,
                                    const char **error) {
    size_t pos = 0U;
    bool at_line_start = true;
    uint32_t depth = 0U;
    uint64_t levels = 0U;
    guard_open_span_t open = {false, 0U, ""};
    uint32_t count = 0U;
    while (pos < len) {
        char ch = src[pos];
        if (at_line_start && ch == '#') {
            size_t start = pos;
            while (pos < len && src[pos] != '\n') {
                if (src[pos] == '\\' && pos + 1U < len && src[pos + 1U] == '\n') {
                    pos += 2U;
                } else {
                    pos++;
                }
            }
            size_t end = pos;
            if (pos < len && src[pos] == '\n') {
                pos++;
            }
            at_line_start = true;
            size_t scan = start + 1U;
            while (scan < end && (src[scan] == ' ' || src[scan] == '\t')) {
                scan++;
            }
            if (scan < end && src[scan] >= '0' && src[scan] <= '9') {
                guard_line_dir_t dir;
                if (guard_parse_line_dir(src, start, end - start, &dir)) {
                    if (dir.flag_enter) {
                        if (depth >= 64U) {
                            *error = "include nesting too deep";
                            return false;
                        }
                        depth++;
                        levels = levels << 1U | (dir.flag_sys ? 1U : 0U);
                    } else if (dir.flag_return && depth > 0U) {
                        depth--;
                        levels >>= 1U;
                    }
                    if (!guard_move_span(&open, &dir, dir.flag_sys && (levels & 1U) != 0U, start, end, sys, &count, error)) {
                        return false;
                    }
                }
            }
            continue;
        }
        if (ch == '\n') {
            at_line_start = true;
        } else if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\f' && ch != '\v') {
            at_line_start = false;
        }
        pos++;
    }
    *out_count = count;
    return true;
}

static bool guard_in_sys_span(size_t off, uint32_t span_count) {
    for (uint32_t i = 0U; i < span_count; i++) {
        if (off >= g_guard_spans[i].start && off < g_guard_spans[i].end) {
            return true;
        }
    }
    return false;
}

static bool is_ident_start(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
}

static bool is_ident_char(char ch) {
    return is_ident_start(ch) || (ch >= '0' && ch <= '9');
}

static bool is_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
}

static void skip_quoted(guard_lex_t *lex, char quote) {
    lex->pos++;
    while (lex->pos < lex->len) {
        char ch = lex->src[lex->pos++];
        if (ch == '\\' && lex->pos < lex->len) {
            lex->pos++;
        } else if (ch == quote) {
            return;
        }
    }
}

static bool starts_string_prefix(const char *src, size_t len, size_t pos, size_t *out_skip) {
    if (pos + 1U < len && (src[pos] == 'L' || src[pos] == 'u' || src[pos] == 'U') &&
        (src[pos + 1U] == '"' || src[pos + 1U] == '\'')) {
        *out_skip = 1U;
        return true;
    }
    if (pos + 2U < len && src[pos] == 'u' && src[pos + 1U] == '8' &&
        (src[pos + 2U] == '"' || src[pos + 2U] == '\'')) {
        *out_skip = 2U;
        return true;
    }
    return false;
}

static guard_tok_t next_sig_tok(guard_lex_t *lex) {
    while (lex->pos < lex->len) {
        char ch = lex->src[lex->pos];
        if (is_space(ch)) {
            if (ch == '\n') {
                lex->at_line_start = true;
            }
            lex->pos++;
            continue;
        }
        if (lex->at_line_start && ch == '#') {
            size_t start = lex->pos;
            while (lex->pos < lex->len && lex->src[lex->pos] != '\n') {
                if (lex->src[lex->pos] == '\\' && lex->pos + 1U < lex->len && lex->src[lex->pos + 1U] == '\n') {
                    lex->pos += 2U;
                } else {
                    lex->pos++;
                }
            }
            size_t end = lex->pos;
            if (lex->pos < lex->len && lex->src[lex->pos] == '\n') {
                lex->pos++;
            }
            lex->at_line_start = true;
            size_t scan = start + 1U;
            while (scan < end && (lex->src[scan] == ' ' || lex->src[scan] == '\t')) {
                scan++;
            }
            if (scan < end && lex->src[scan] >= '0' && lex->src[scan] <= '9') {
                continue;
            }
            guard_tok_t dir = {GT_OTHER_DIR, start, end - start};
            return dir;
        }
        lex->at_line_start = false;
        size_t str_skip = 0U;
        if (starts_string_prefix(lex->src, lex->len, lex->pos, &str_skip)) {
            size_t start = lex->pos;
            lex->pos += str_skip;
            char quote = lex->src[lex->pos];
            skip_quoted(lex, quote);
            guard_tok_t tok = {(quote == '"') ? GT_STRING : GT_CHAR, start, lex->pos - start};
            return tok;
        }
        if (ch == '"' || ch == '\'') {
            size_t start = lex->pos;
            skip_quoted(lex, ch);
            guard_tok_t tok = {(ch == '"') ? GT_STRING : GT_CHAR, start, lex->pos - start};
            return tok;
        }
        if (is_ident_start(ch)) {
            size_t start = lex->pos;
            while (lex->pos < lex->len && is_ident_char(lex->src[lex->pos])) {
                lex->pos++;
            }
            guard_tok_t tok = {GT_IDENT, start, lex->pos - start};
            return tok;
        }
        if (ch >= '0' && ch <= '9') {
            size_t start = lex->pos;
            while (lex->pos < lex->len) {
                char nc = lex->src[lex->pos];
                if (is_ident_char(nc) || nc == '.') {
                    lex->pos++;
                } else if ((nc == '+' || nc == '-') && lex->pos > start &&
                           (lex->src[lex->pos - 1U] == 'e' || lex->src[lex->pos - 1U] == 'E' ||
                            lex->src[lex->pos - 1U] == 'p' || lex->src[lex->pos - 1U] == 'P')) {
                    lex->pos++;
                } else {
                    break;
                }
            }
            guard_tok_t tok = {GT_NUMBER, start, lex->pos - start};
            return tok;
        }
        size_t start = lex->pos;
        if (ch == '-' && lex->pos + 1U < lex->len && lex->src[lex->pos + 1U] == '>') {
            lex->pos += 2U;
        } else if (ch == '.' && lex->pos + 2U < lex->len && lex->src[lex->pos + 1U] == '.' &&
                   lex->src[lex->pos + 2U] == '.') {
            lex->pos += 3U;
        } else {
            lex->pos++;
        }
        guard_tok_t tok = {GT_PUNCT, start, lex->pos - start};
        return tok;
    }
    guard_tok_t eof = {GT_EOF, lex->pos, 0U};
    return eof;
}

static bool gtok_eq(const char *src, guard_tok_t tok, const char *word) {
    size_t wlen = strlen(word);
    return tok.len == wlen && memcmp(src + tok.off, word, wlen) == 0;
}

static bool gtok_same(const char *a, guard_tok_t ta, const char *b, guard_tok_t tb) {
    return ta.kind == tb.kind && ta.len == tb.len && memcmp(a + ta.off, b + tb.off, ta.len) == 0;
}

static bool is_horiz_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\f' || ch == '\v';
}

static size_t skip_horiz_and_cont(const char *src, size_t len, size_t pos) {
    while (pos < len) {
        if (is_horiz_space(src[pos])) {
            pos++;
        } else if (src[pos] == '\\' && pos + 1U < len && src[pos + 1U] == '\n') {
            pos += 2U;
        } else {
            break;
        }
    }
    return pos;
}

static size_t read_word_with_cont(const char *src, size_t len, size_t pos, char *out, size_t cap) {
    size_t out_len = 0U;
    while (pos < len) {
        if (src[pos] == '\\' && pos + 1U < len && src[pos + 1U] == '\n') {
            pos += 2U;
            continue;
        }
        if (!is_ident_char(src[pos])) {
            break;
        }
        if (out_len + 1U < cap) {
            out[out_len++] = src[pos];
        }
        pos++;
    }
    out[out_len] = '\0';
    return pos;
}

static bool is_allowed_pragma_body(const char *text, size_t len) {
    size_t pos = skip_horiz_and_cont(text, len, 0U);
    char first[64];
    pos = read_word_with_cont(text, len, pos, first, sizeof first);
    if (strcmp(first, "once") == 0) {
        pos = skip_horiz_and_cont(text, len, pos);
        return pos == len;
    }
    if (strcmp(first, "clang") == 0) {
        if (pos == len || (!is_horiz_space(text[pos]) && text[pos] != '\\')) {
            return false;
        }
        pos = skip_horiz_and_cont(text, len, pos);
        char second[64];
        pos = read_word_with_cont(text, len, pos, second, sizeof second);
        if (strcmp(second, "diagnostic") != 0) {
            return false;
        }
        for (size_t i = pos; i < len; i++) {
            if (text[i] == '#') {
                return false;
            }
        }
        return pos == len || is_horiz_space(text[pos]) || text[pos] == '\n';
    }
    return false;
}

static bool unescape_pragma_string(const char *src, guard_tok_t str_tok, char *out, size_t cap, size_t *out_len) {
    if (str_tok.kind != GT_STRING || str_tok.len < 2U || src[str_tok.off] != '"' ||
        src[str_tok.off + str_tok.len - 1U] != '"') {
        return false;
    }
    size_t pos = str_tok.off + 1U;
    size_t end = str_tok.off + str_tok.len - 1U;
    size_t len = 0U;
    while (pos < end) {
        char ch = src[pos++];
        if (ch == '\\') {
            if (pos >= end) {
                return false;
            }
            char next = src[pos++];
            if (next == '"' || next == '\\') {
                ch = next;
            } else {
                return false;
            }
        }
        if (len + 1U >= cap) {
            return false;
        }
        out[len++] = ch;
    }
    out[len] = '\0';
    *out_len = len;
    return true;
}

bool promise_check_pragmas(const char *src, size_t len, const char **error) {
    guard_lex_t lex = {src, len, 0U, true};
    for (;;) {
        guard_tok_t tok = next_sig_tok(&lex);
        if (tok.kind == GT_EOF) {
            return true;
        }
        if (tok.kind == GT_OTHER_DIR) {
            const char *dir = src + tok.off;
            size_t pos = skip_horiz_and_cont(dir, tok.len, 1U);
            char kw[64];
            pos = read_word_with_cont(dir, tok.len, pos, kw, sizeof kw);
            if (strcmp(kw, "pragma") != 0) {
                (void)snprintf(g_guard_error, sizeof g_guard_error, "disallowed directive in promise input: #%s", kw);
                *error = g_guard_error;
                return false;
            }
            if (!is_allowed_pragma_body(dir + pos, tok.len - pos) && !two_texts_words(dir + pos, tok.len - pos)) {
                char snippet[128];
                size_t copy = tok.len < sizeof snippet - 1U ? tok.len : sizeof snippet - 1U;
                memcpy(snippet, dir, copy);
                snippet[copy] = '\0';
                (void)snprintf(g_guard_error, sizeof g_guard_error, "disallowed pragma in promise input: %s", snippet);
                *error = g_guard_error;
                return false;
            }
            continue;
        }
        if (tok.kind == GT_IDENT && gtok_eq(src, tok, "_Pragma")) {
            guard_tok_t lparen = next_sig_tok(&lex);
            guard_tok_t str_tok = next_sig_tok(&lex);
            guard_tok_t rparen = next_sig_tok(&lex);
            char body[PROMISE_REASON_MAX];
            size_t body_len = 0U;
            if (!gtok_eq(src, lparen, "(") || !gtok_eq(src, rparen, ")") ||
                !unescape_pragma_string(src, str_tok, body, sizeof body, &body_len) ||
                !is_allowed_pragma_body(body, body_len)) {
                *error = "disallowed _Pragma in promise input";
                return false;
            }
        }
    }
}

static bool is_asm_keyword(const char *src, guard_tok_t tok) {
    return gtok_eq(src, tok, "asm") || gtok_eq(src, tok, "__asm") || gtok_eq(src, tok, "__asm__");
}

static bool has_prefix(const char *name, size_t len, const char *prefix) {
    size_t plen = strlen(prefix);
    return len >= plen && memcmp(name, prefix, plen) == 0;
}

static bool is_restricted_builtin_prefix(const char *name, size_t len) {
    return has_prefix(name, len, "__builtin_") || has_prefix(name, len, "__sync_") ||
           has_prefix(name, len, "__atomic_") || has_prefix(name, len, "__c11_") ||
           has_prefix(name, len, "__CPROVER_");
}

static bool is_allowed_builtin(const char *name, size_t len) {
    static const char *const allowed[] = {
        "__builtin_offsetof",     "__builtin_expect",       "__builtin_add_overflow",
        "__builtin_sub_overflow", "__builtin_mul_overflow", "__builtin_trap"
    };
    for (size_t i = 0U; i < sizeof allowed / sizeof allowed[0]; i++) {
        size_t alen = strlen(allowed[i]);
        if (len == alen && memcmp(name, allowed[i], alen) == 0) {
            return true;
        }
    }
    return false;
}

static bool is_reserved_c_ident(const char *name, size_t len) {
    if (len < 2U || name[0] != '_') {
        return false;
    }
    return name[1] == '_' || (name[1] >= 'A' && name[1] <= 'Z');
}

static bool is_allowed_reserved_ident(const char *name, size_t len) {
    static const char *const allowed[] = {
        "_Alignas",          "_Alignof",            "_Atomic",            "_Bool",
        "_Complex",          "_Generic",            "_Imaginary",         "_Noreturn",
        "_Pragma",           "_Static_assert",      "_Thread_local",      "__attribute__",
        "__func__",          "__FILE__",            "__LINE__",           "__DATE__",
        "__TIME__",          "__STDC__",            "__STDC_VERSION__",   "__STDC_HOSTED__",
        "__STDC_UTF_16__",   "__STDC_UTF_32__",     "__STDC_NO_ATOMICS__","__STDC_NO_COMPLEX__",
        "__STDC_NO_THREADS__","__STDC_NO_VLA__"
    };
    if (is_allowed_builtin(name, len)) {
        return true;
    }
    for (size_t i = 0U; i < sizeof allowed / sizeof allowed[0]; i++) {
        size_t alen = strlen(allowed[i]);
        if (len == alen && memcmp(name, allowed[i], alen) == 0) {
            return true;
        }
    }
    return false;
}

bool promise_check_reserved_allowlist(const char *src, size_t len, const promise_sys_state_t *sys, const char **error) {
    uint32_t span_count = 0U;
    if (!guard_collect_sys_spans(src, len, sys, &span_count, error)) {
        return false;
    }
    guard_lex_t lex = {src, len, 0U, true};
    for (;;) {
        guard_tok_t tok = next_sig_tok(&lex);
        if (tok.kind == GT_EOF) {
            return true;
        }
        if (tok.kind != GT_IDENT) {
            continue;
        }
        const char *name = src + tok.off;
        if (is_restricted_builtin_prefix(name, tok.len)) {
            if (!is_allowed_builtin(name, tok.len)) {
                char copy_buf[PROMISE_PROP_MAX];
                size_t copy = tok.len < sizeof copy_buf - 1U ? tok.len : sizeof copy_buf - 1U;
                memcpy(copy_buf, name, copy);
                copy_buf[copy] = '\0';
                (void)snprintf(g_guard_error, sizeof g_guard_error, "disallowed built-in identifier: %s", copy_buf);
                *error = g_guard_error;
                return false;
            }
            continue;
        }
        if (is_reserved_c_ident(name, tok.len) && !is_allowed_reserved_ident(name, tok.len) &&
            !guard_in_sys_span(tok.off, span_count)) {
            char copy_buf[PROMISE_PROP_MAX];
            size_t copy = tok.len < sizeof copy_buf - 1U ? tok.len : sizeof copy_buf - 1U;
            memcpy(copy_buf, name, copy);
            copy_buf[copy] = '\0';
            (void)snprintf(g_guard_error, sizeof g_guard_error, "disallowed reserved identifier: %s", copy_buf);
            *error = g_guard_error;
            return false;
        }
    }
}

static bool is_allowed_attr_name(const char *name, size_t len) {
    static const char *const allowed[] = {
        "always_inline", "__always_inline__", "noinline",           "__noinline__",
        "unused",        "__unused__",        "warn_unused_result", "__warn_unused_result__"
    };
    for (size_t i = 0U; i < sizeof allowed / sizeof allowed[0]; i++) {
        size_t alen = strlen(allowed[i]);
        if (len == alen && memcmp(name, allowed[i], alen) == 0) {
            return true;
        }
    }
    return false;
}

static bool skip_balanced_parens(guard_lex_t *lex, const char *src) {
    uint32_t depth = 1U;
    while (depth > 0U) {
        guard_tok_t tok = next_sig_tok(lex);
        if (tok.kind == GT_EOF) {
            return false;
        }
        if (gtok_eq(src, tok, "(")) {
            depth++;
        } else if (gtok_eq(src, tok, ")")) {
            depth--;
        }
    }
    return true;
}

static bool check_one_attr_list(guard_lex_t *lex, const char *src, const char **error) {
    guard_tok_t p1 = next_sig_tok(lex);
    guard_tok_t p2 = next_sig_tok(lex);
    if (!gtok_eq(src, p1, "(") || !gtok_eq(src, p2, "(")) {
        *error = "malformed __attribute__ in promise input";
        return false;
    }
    for (;;) {
        guard_tok_t tok = next_sig_tok(lex);
        if (tok.kind == GT_EOF) {
            *error = "unterminated __attribute__ in promise input";
            return false;
        }
        if (gtok_eq(src, tok, ",")) {
            continue;
        }
        if (gtok_eq(src, tok, ")")) {
            guard_tok_t close2 = next_sig_tok(lex);
            if (!gtok_eq(src, close2, ")")) {
                *error = "malformed __attribute__ closing in promise input";
                return false;
            }
            return true;
        }
        if (tok.kind != GT_IDENT || !is_allowed_attr_name(src + tok.off, tok.len)) {
            char copy_buf[PROMISE_NAME_MAX];
            size_t copy = tok.len < sizeof copy_buf - 1U ? tok.len : sizeof copy_buf - 1U;
            memcpy(copy_buf, src + tok.off, copy);
            copy_buf[copy] = '\0';
            (void)snprintf(g_guard_error, sizeof g_guard_error, "disallowed attribute in promise input: %s", copy_buf);
            *error = g_guard_error;
            return false;
        }
        guard_lex_t peek = *lex;
        guard_tok_t next = next_sig_tok(&peek);
        if (gtok_eq(src, next, "(")) {
            *lex = peek;
            if (!skip_balanced_parens(lex, src)) {
                *error = "unterminated __attribute__ argument list";
                return false;
            }
        }
    }
}

bool promise_check_attributes(const char *src, size_t len, const promise_sys_state_t *sys, const char **error) {
    uint32_t span_count = 0U;
    if (!guard_collect_sys_spans(src, len, sys, &span_count, error)) {
        return false;
    }
    guard_lex_t lex = {src, len, 0U, true};
    for (;;) {
        guard_tok_t tok = next_sig_tok(&lex);
        if (tok.kind == GT_EOF) {
            return true;
        }
        if (tok.kind == GT_IDENT && (gtok_eq(src, tok, "__attribute__") || gtok_eq(src, tok, "__attribute")) &&
            !guard_in_sys_span(tok.off, span_count)) {
            if (!check_one_attr_list(&lex, src, error)) {
                return false;
            }
        }
    }
}

static bool is_type_qual_tok(const char *src, guard_tok_t tok) {
    return tok.kind == GT_IDENT &&
           (gtok_eq(src, tok, "const") || gtok_eq(src, tok, "volatile") || gtok_eq(src, tok, "restrict") ||
            gtok_eq(src, tok, "_Atomic"));
}

bool promise_check_type_words(const char *src, size_t len, const promise_sys_state_t *sys, const char **error) {
    uint32_t span_count = 0U;
    if (!guard_collect_sys_spans(src, len, sys, &span_count, error)) {
        return false;
    }
    guard_lex_t lex = {src, len, 0U, true};
    bool saw_long = false;
    bool saw_double = false;
    for (;;) {
        guard_tok_t tok = next_sig_tok(&lex);
        if (tok.kind == GT_EOF) {
            return true;
        }
        if (guard_in_sys_span(tok.off, span_count)) {
            saw_long = false;
            saw_double = false;
            continue;
        }
        if (tok.kind == GT_IDENT && gtok_eq(src, tok, "restrict")) {
            *error = "restrict is not allowed in promise input";
            return false;
        }
        if (is_type_qual_tok(src, tok)) {
            continue;
        }
        if (tok.kind == GT_IDENT && gtok_eq(src, tok, "long")) {
            if (saw_double) {
                *error = "long double is not allowed in promise input";
                return false;
            }
            saw_long = true;
            continue;
        }
        if (tok.kind == GT_IDENT && gtok_eq(src, tok, "double")) {
            if (saw_long) {
                *error = "long double is not allowed in promise input";
                return false;
            }
            saw_double = true;
            continue;
        }
        saw_long = false;
        saw_double = false;
    }
}

bool promise_check_no_asm_tokens(const char *src, size_t len, const promise_sys_state_t *sys, const char **error) {
    uint32_t span_count = 0U;
    if (!guard_collect_sys_spans(src, len, sys, &span_count, error)) {
        return false;
    }
    guard_lex_t lex = {src, len, 0U, true};
    for (;;) {
        guard_tok_t tok = next_sig_tok(&lex);
        if (tok.kind == GT_EOF) {
            return true;
        }
        if (tok.kind == GT_IDENT && is_asm_keyword(src, tok) && !guard_in_sys_span(tok.off, span_count)) {
            *error = "assembly construct is not allowed in promise input";
            return false;
        }
    }
}

bool promise_check_no_reserved_names(const char *src, size_t len, const char **error) {
    return promise_reserved_names(src, len, error);
}

static bool expect_seq(guard_lex_t *lex, const char *const *words, size_t count) {
    for (size_t i = 0U; i < count; i++) {
        guard_tok_t tok = next_sig_tok(lex);
        if (!gtok_eq(lex->src, tok, words[i])) {
            return false;
        }
    }
    return true;
}

static bool expect_ident_prefixed_word(guard_lex_t *lex, const char *fname, const char *suffix) {
    guard_tok_t tok = next_sig_tok(lex);
    if (tok.kind != GT_IDENT) {
        return false;
    }
    char want[PROMISE_PROP_MAX];
    int n = snprintf(want, sizeof want, "%s%s", fname, suffix);
    return n > 0 && (size_t)n < sizeof want && gtok_eq(lex->src, tok, want);
}

static bool expect_word_prefixed_ident(guard_lex_t *lex, const char *prefix, const char *fname) {
    guard_tok_t tok = next_sig_tok(lex);
    if (tok.kind != GT_IDENT) {
        return false;
    }
    char want[PROMISE_PROP_MAX];
    int n = snprintf(want, sizeof want, "%s%s", prefix, fname);
    return n > 0 && (size_t)n < sizeof want && gtok_eq(lex->src, tok, want);
}

static bool match_promise_prove_tail(guard_lex_t *p_lex, guard_tok_t first_p, char out_name[PROMISE_NAME_MAX]) {
    if (!gtok_eq(p_lex->src, first_p, "extern")) {
        return false;
    }
    static const char *const kw[] = {"const", "char"};
    if (!expect_seq(p_lex, kw, 2U)) {
        return false;
    }
    guard_tok_t marker = next_sig_tok(p_lex);
    static const char prefix[] = "ctest_promise_marker_";
    size_t plen = sizeof prefix - 1U;
    if (marker.kind != GT_IDENT || marker.len <= plen || memcmp(p_lex->src + marker.off, prefix, plen) != 0) {
        return false;
    }
    size_t nlen = marker.len - plen;
    if (nlen >= PROMISE_NAME_MAX) {
        return false;
    }
    memcpy(out_name, p_lex->src + marker.off + plen, nlen);
    out_name[nlen] = '\0';
    static const char *const tail[] = {"[", "1", "]", ";"};
    return expect_seq(p_lex, tail, 4U);
}

static bool match_promise_test_tail(guard_lex_t *t_lex, guard_tok_t first_t, const char *fname) {
    if (!gtok_eq(t_lex->src, first_t, "static")) {
        return false;
    }
    static const char *const s0[] = {"void"};
    if (!expect_seq(t_lex, s0, 1U) || !expect_ident_prefixed_word(t_lex, fname, "_promise_body")) {
        return false;
    }
    static const char *const s1[] = {"(", "ctest_t", "*", "t", ",", "ctest_draw_t", "*", "draw", ")", "{", "struct"};
    if (!expect_seq(t_lex, s1, 11U) || !expect_ident_prefixed_word(t_lex, fname, "_given")) {
        return false;
    }
    static const char *const s2[] = {"given", ";", "struct"};
    if (!expect_seq(t_lex, s2, 3U) || !expect_ident_prefixed_word(t_lex, fname, "_got")) {
        return false;
    }
    static const char *const s3[] = {
        "got", ";", "memset", "(", "&", "given", ",", "0", ",", "sizeof", "given", ")", ";",
        "memset", "(", "&", "got", ",", "0", ",", "sizeof", "got", ")", ";"
    };
    if (!expect_seq(t_lex, s3, 24U) || !expect_ident_prefixed_word(t_lex, fname, "_draw")) {
        return false;
    }
    static const char *const s4[] = {"(", "draw", ",", "&", "given", ")", ";", "if", "(", "!"};
    if (!expect_seq(t_lex, s4, 10U) || !expect_ident_prefixed_word(t_lex, fname, "_requires")) {
        return false;
    }
    static const char *const s5[] = {
        "(", "&", "given", ")", ")", "{", "ctest_reject", "(", "draw", ")", ";", "return", ";", "}"
    };
    if (!expect_seq(t_lex, s5, 14U) || !expect_ident_prefixed_word(t_lex, fname, "_run")) {
        return false;
    }
    static const char *const s6[] = {
        "(", "&", "given", ",", "&", "got", ")", ";", "ctest_check", "(", "(", "t", ")", ",", "("
    };
    if (!expect_seq(t_lex, s6, 15U) || !expect_ident_prefixed_word(t_lex, fname, "_ensures")) {
        return false;
    }
    static const char *const s7[] = {"(", "&", "given", ",", "&", "got", ")", ")", "?", "1", ":", "0", ","};
    if (!expect_seq(t_lex, s7, 13U)) {
        return false;
    }
    guard_tok_t file1 = next_sig_tok(t_lex);
    guard_tok_t comma1 = next_sig_tok(t_lex);
    guard_tok_t line1 = next_sig_tok(t_lex);
    guard_tok_t comma2 = next_sig_tok(t_lex);
    guard_tok_t expr_str = next_sig_tok(t_lex);
    if (file1.kind != GT_STRING || !gtok_eq(t_lex->src, comma1, ",") || line1.kind != GT_NUMBER ||
        !gtok_eq(t_lex->src, comma2, ",") || expr_str.kind != GT_STRING) {
        return false;
    }
    char want_expr[PROMISE_PROP_MAX];
    int n = snprintf(want_expr, sizeof want_expr, "\"%s_ensures(&given, &got)\"", fname);
    if (n <= 0 || (size_t)n >= sizeof want_expr || !gtok_eq(t_lex->src, expr_str, want_expr)) {
        return false;
    }
    static const char *const s8[] = {")", ";", "}", "static", "void"};
    if (!expect_seq(t_lex, s8, 5U) || !expect_word_prefixed_ident(t_lex, "t_", fname)) {
        return false;
    }
    static const char *const s9[] = {"(", "ctest_t", "*", "t", ")", "{", "ctest_property_promise", "(", "t", ","};
    if (!expect_seq(t_lex, s9, 10U) || !expect_ident_prefixed_word(t_lex, fname, "_promise_body")) {
        return false;
    }
    guard_tok_t comma3 = next_sig_tok(t_lex);
    guard_tok_t file2 = next_sig_tok(t_lex);
    guard_tok_t comma4 = next_sig_tok(t_lex);
    guard_tok_t line2 = next_sig_tok(t_lex);
    if (!gtok_eq(t_lex->src, comma3, ",") || !gtok_same(t_lex->src, file1, t_lex->src, file2) ||
        !gtok_eq(t_lex->src, comma4, ",") || !gtok_same(t_lex->src, line1, t_lex->src, line2)) {
        return false;
    }
    static const char *const s10[] = {")", ";", "}"};
    return expect_seq(t_lex, s10, 3U);
}

static bool match_suite_prove_tail(guard_lex_t *p_lex, guard_tok_t first_p) {
    if (!gtok_eq(p_lex->src, first_p, "_Static_assert")) {
        return false;
    }
    static const char *const seq[] = {"(", "1", ",", "\"ctest_suite\"", ")", ";"};
    return expect_seq(p_lex, seq, 6U);
}

static bool match_suite_test_tail(guard_lex_t *t_lex, guard_tok_t first_t) {
    if (!gtok_eq(t_lex->src, first_t, "int")) {
        return false;
    }
    static const char *const head[] = {
        "main", "(", "int", "argc", ",", "char", "*", "*", "argv", ")", "{",
        "static", "const", "ctest_case_t", "ctest_cases_", "[", "]", "=", "{"
    };
    if (!expect_seq(t_lex, head, 19U)) {
        return false;
    }
    for (;;) {
        guard_tok_t tok = next_sig_tok(t_lex);
        if (gtok_eq(t_lex->src, tok, "}")) {
            break;
        }
        if (!gtok_eq(t_lex->src, tok, "{")) {
            return false;
        }
        guard_tok_t name_str = next_sig_tok(t_lex);
        guard_tok_t comma = next_sig_tok(t_lex);
        guard_tok_t fn_id = next_sig_tok(t_lex);
        guard_tok_t rbrace = next_sig_tok(t_lex);
        if (name_str.kind != GT_STRING || !gtok_eq(t_lex->src, comma, ",") || fn_id.kind != GT_IDENT ||
            !gtok_eq(t_lex->src, rbrace, "}")) {
            return false;
        }
        guard_lex_t peek = *t_lex;
        guard_tok_t next = next_sig_tok(&peek);
        if (gtok_eq(t_lex->src, next, ",")) {
            *t_lex = peek;
        } else if (!gtok_eq(t_lex->src, next, "}")) {
            return false;
        }
    }
    static const char *const mid[] = {";", "return", "ctest_run", "(", "argc", ",", "argv", ",", "("};
    if (!expect_seq(t_lex, mid, 9U)) {
        return false;
    }
    guard_tok_t suite_name = next_sig_tok(t_lex);
    if (suite_name.kind != GT_STRING) {
        return false;
    }
    static const char *const tail[] = {
        ")", ",", "ctest_cases_", ",", "sizeof", "ctest_cases_", "/", "sizeof", "ctest_cases_", "[", "0", "]", ")",
        ";", "}"
    };
    return expect_seq(t_lex, tail, 15U);
}

bool promise_verify_prove_test_equiv(const char *prove_src, size_t prove_len, const char *test_src, size_t test_len,
                                     const char **error) {
    guard_lex_t p_lex = {prove_src, prove_len, two_texts_line(prove_src, prove_len), true};
    guard_lex_t t_lex = {test_src, test_len, two_texts_line(test_src, test_len), true};
    uint32_t promise_pairs = 0U;
    for (;;) {
        guard_tok_t pt = next_sig_tok(&p_lex);
        guard_tok_t tt = next_sig_tok(&t_lex);
        if (pt.kind == GT_EOF && tt.kind == GT_EOF) {
            if (promise_pairs == 0U) {
                *error = "no matching PROMISE expansion between prove and test inputs";
                return false;
            }
            return true;
        }
        if (gtok_same(prove_src, pt, test_src, tt)) {
            continue;
        }
        char fname[PROMISE_NAME_MAX];
        guard_lex_t p_save = p_lex;
        guard_lex_t t_save = t_lex;
        if (match_promise_prove_tail(&p_lex, pt, fname) && match_promise_test_tail(&t_lex, tt, fname)) {
            promise_pairs++;
            continue;
        }
        p_lex = p_save;
        t_lex = t_save;
        if (match_suite_prove_tail(&p_lex, pt) && match_suite_test_tail(&t_lex, tt)) {
            continue;
        }
        *error = "preprocessed text differs with and without CTEST_PROMISE_PROVE";
        return false;
    }
}

static uint32_t find_top_field(const json_doc_t *doc, const char *key) {
    const json_node_t *root = json_get(doc, doc->root);
    if (root == NULL || root->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    for (uint32_t elem = root->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        uint32_t msg_type = json_obj_find(doc, elem, "messageType");
        if (msg_type != JSON_NONE && json_str_equals(doc, msg_type, "ERROR")) {
            return JSON_NONE;
        }
        uint32_t found = json_obj_find(doc, elem, key);
        if (found != JSON_NONE) {
            return found;
        }
    }
    return JSON_NONE;
}

static uint32_t get_sub_elem(const json_doc_t *doc, uint32_t obj_id, uint32_t index) {
    uint32_t sub_id = json_obj_find(doc, obj_id, "sub");
    const json_node_t *sub = json_get(doc, sub_id);
    if (sub == NULL || sub->kind != JSON_ARRAY) {
        return JSON_NONE;
    }
    uint32_t cur = 0U;
    for (uint32_t elem = sub->first_child; elem != JSON_NONE; elem = json_get(doc, elem)->next_sibling) {
        if (cur == index) {
            return elem;
        }
        cur++;
    }
    return JSON_NONE;
}

static uint32_t find_id_node(const json_doc_t *doc, uint32_t named_sub, const char *key) {
    uint32_t entry = json_obj_find(doc, named_sub, key);
    return (entry == JSON_NONE) ? JSON_NONE : json_obj_find(doc, entry, "id");
}

static void enqueue_fn(uint32_t fn_count, const char *name, uint32_t *qtail) {
    for (uint32_t i = 0U; i < fn_count; i++) {
        if (!g_fn_visited[i] && strcmp(g_fn_names[i], name) == 0) {
            g_fn_visited[i] = true;
            g_fn_queue[(*qtail)++] = i;
            return;
        }
    }
}

static bool json_bool_is(const json_doc_t *doc, uint32_t node_id, const char *lit) {
    const json_node_t *node = json_get(doc, node_id);
    if (node == NULL || node->kind != JSON_BOOL) {
        return false;
    }
    size_t want = strlen(lit);
    return node->val_len == want && memcmp(doc->text + node->val_off, lit, want) == 0;
}

static const char *cannot_follow_callee(const char *name) {
    if (strcmp(name, "abort") == 0 || strcmp(name, "exit") == 0 || strcmp(name, "_Exit") == 0 ||
        strcmp(name, "malloc") == 0) {
        return name;
    }
    if (strcmp(name, "__assert_fail") == 0) {
        return "assert or __CPROVER_assert";
    }
    return NULL;
}

static bool assert_from_source(const json_doc_t *doc, uint32_t ins) {
    uint32_t loc = json_obj_find(doc, ins, "sourceLocation");
    uint32_t file_id = json_obj_find(doc, loc, "file");
    if (file_id != JSON_NONE && json_str_equals(doc, file_id, PROMISE_HARNESS_FILE)) {
        return false;
    }
    uint32_t prop = json_obj_find(doc, loc, "propertyClass");
    return prop != JSON_NONE && json_str_equals(doc, prop, "assertion");
}

static bool cannot_follow_error(const char *name, const char *fname, const char **error) {
    (void)snprintf(g_guard_error, sizeof g_guard_error,
                   "the prover cannot follow %s, called by %s: a path that ends there would count as kept", name, fname);
    *error = g_guard_error;
    return false;
}

/* Every step of a body of the prover's own library stands in a file with the name of that function. */
static bool body_from_prover(const json_doc_t *doc, uint32_t instrs_id, const char *fname) {
    char library[PROMISE_PROP_MAX + 32U];
    (void)snprintf(library, sizeof library, "<builtin-library-%s>", fname);
    const json_node_t *instrs = json_get(doc, instrs_id);
    for (uint32_t ins = instrs->first_child; ins != JSON_NONE; ins = json_get(doc, ins)->next_sibling) {
        uint32_t file_id = json_obj_find(doc, json_obj_find(doc, ins, "sourceLocation"), "file");
        if (file_id != JSON_NONE && json_str_equals(doc, file_id, library)) {
            return true;
        }
    }
    return false;
}

static bool audit_fn_assumes(const json_doc_t *doc, uint32_t fn_idx, const char *entry_fn, uint32_t expected_assumes,
                             uint32_t fn_count, uint32_t *qtail, const char **error) {
    const char *fname = g_fn_names[fn_idx];
    uint32_t internal_id = json_obj_find(doc, g_fn_nodes[fn_idx], "isInternal");
    uint32_t body_id = json_obj_find(doc, g_fn_nodes[fn_idx], "isBodyAvailable");
    if (!json_bool_is(doc, internal_id, "true") && strncmp(fname, "__CPROVER_", 10) != 0 &&
        !is_allowed_builtin(fname, strlen(fname)) && json_bool_is(doc, body_id, "false")) {
        (void)snprintf(g_guard_error, sizeof g_guard_error,
                       "missing body for function %s (library model or preprocessor failed)", fname);
        *error = g_guard_error;
        return false;
    }
    bool is_entry = (strcmp(fname, entry_fn) == 0);
    uint32_t seen_assumes = 0U;
    uint32_t instrs_id = json_obj_find(doc, g_fn_nodes[fn_idx], "instructions");
    const json_node_t *instrs = json_get(doc, instrs_id);
    if (instrs == NULL || instrs->kind != JSON_ARRAY) {
        return true;
    }
    if (library_kind(fname) == LIBRARY_UNKNOWN && body_from_prover(doc, instrs_id, fname)) {
        promise_agree_refuse_library(fname);
    }
    for (uint32_t ins = instrs->first_child; ins != JSON_NONE; ins = json_get(doc, ins)->next_sibling) {
        uint32_t iid = json_obj_find(doc, ins, "instructionId");
        if (iid != JSON_NONE && json_str_equals(doc, iid, "ASSERT") && assert_from_source(doc, ins)) {
            return cannot_follow_error("assert or __CPROVER_assert", fname, error);
        }
        if (iid != JSON_NONE && json_str_equals(doc, iid, "ASSUME")) {
            uint32_t loc = json_obj_find(doc, ins, "sourceLocation");
            uint32_t file_id = json_obj_find(doc, loc, "file");
            bool from_harness = (file_id != JSON_NONE && json_str_equals(doc, file_id, PROMISE_HARNESS_FILE));
            if (!is_entry || !from_harness || seen_assumes >= expected_assumes) {
                (void)snprintf(g_guard_error, sizeof g_guard_error, "assumption outside runner harness in function %s",
                               fname);
                *error = g_guard_error;
                return false;
            }
            seen_assumes++;
        }
        if (iid != JSON_NONE && json_str_equals(doc, iid, "FUNCTION_CALL")) {
            uint32_t loc = json_obj_find(doc, ins, "sourceLocation");
            uint32_t file_id = json_obj_find(doc, loc, "file");
            bool from_harness = (file_id != JSON_NONE && json_str_equals(doc, file_id, PROMISE_HARNESS_FILE));
            uint32_t code = json_obj_find(doc, ins, "code");
            uint32_t callee = get_sub_elem(doc, code, 1U);
            uint32_t cns = json_obj_find(doc, callee, "namedSub");
            uint32_t cid = find_id_node(doc, cns, "identifier");
            const json_node_t *cn = json_get(doc, cid);
            if (cn != NULL && cn->kind == JSON_STRING) {
                char cname[PROMISE_PROP_MAX];
                (void)json_copy_string(doc, cn->val_off, cn->val_len, cname, sizeof cname);
                size_t clen = strlen(cname);
                const char *stop = cannot_follow_callee(cname);
                if (!from_harness && stop != NULL) {
                    return cannot_follow_error(stop, fname, error);
                }
                if (!from_harness && is_restricted_builtin_prefix(cname, clen) && !is_allowed_builtin(cname, clen)) {
                    (void)snprintf(g_guard_error, sizeof g_guard_error,
                                   "disallowed built-in call %s in function %s", cname, fname);
                    *error = g_guard_error;
                    return false;
                }
                enqueue_fn(fn_count, cname, qtail);
            }
        }
    }
    return true;
}

/* The parse tree is a plain text, so nothing in it says that it is whole. The text that the prover reads gets a last line of the runner, and the
 * answer has to end with it. The name there holds the hash of the text, so the text itself cannot have it. */
static bool write_marked_text(const char *input_path, char path[PROMISE_PATH_MAX], const char **error) {
    static char text[PROMISE_INPUT_LIMIT_BYTES + LAST_LINE_MAX];
    FILE *file = fopen(input_path, "rb");
    if (file == NULL) {
        *error = "cannot read a text for its parse tree";
        return false;
    }
    size_t length = fread(text, 1U, PROMISE_INPUT_LIMIT_BYTES, file);
    bool whole = ferror(file) == 0 && fgetc(file) == EOF;
    if (fclose(file) != 0 || !whole) {
        *error = "cannot read a text for its parse tree";
        return false;
    }
    promise_sha256_hex((const unsigned char *)text, length, g_text_hash);
    int added = snprintf(text + length, LAST_LINE_MAX, "\n# 1 \"ctest_text_end\"\nextern const char ctest_text_end_%s[1];\n",
                         g_text_hash);
    return promise_write_temp_file(text, length + (size_t)added, path, error);
}

static bool ends_with_last_line(const char *text, size_t length) {
    char last[LAST_LINE_MAX];
    size_t size = (size_t)snprintf(last, sizeof last, "* base_name: ctest_text_end_%s", g_text_hash);
    while (length > 0U && text[length - 1U] == '\n') {
        length--;
    }
    return length >= size && memcmp(text + length - size, last, size) == 0;
}

static bool check_parse_tree_file(const promise_opts_t *opts, uint32_t fn_count, const char **error, char *err_out,
                                  size_t err_cap) {
    static char *argv[8];
    int argc = 0;
    argv[argc++] = (char *)opts->cbmc_path;
    argv[argc++] = (char *)"--c17";
    argv[argc++] = (char *)"--arch";
    argv[argc++] = (char *)opts->arch;
    argv[argc++] = (char *)"--show-parse-tree";
    static char marked[PROMISE_PATH_MAX];
    if (!write_marked_text(opts->input_path, marked, error)) {
        return false;
    }
    argv[argc++] = marked;
    argv[argc] = NULL;

    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t st = promise_cbmc_run_args(opts->cbmc_path, argv, opts->cbmc_env, &exit_code, &out_len, true,
                                                     error, err_out, err_cap);
    (void)unlink(marked);
    if (st != PROMISE_CALL_OK) {
        return false;
    }
    if (exit_code != 0) {
        *error = "prover failed to inspect parse tree";
        return false;
    }
    const char *buf = promise_stdout_buf();
    if (!ends_with_last_line(buf, out_len)) {
        *error = "the prover gave no whole parse tree";
        return false;
    }
    size_t pos = 0U;
    char cur_fn[PROMISE_PROP_MAX];
    cur_fn[0] = '\0';
    size_t stmt_indent = 0U;
    bool in_loc = false;
    size_t loc_indent = 0U;
    while (pos < out_len) {
        size_t line_start = pos;
        while (pos < out_len && buf[pos] != '\n') {
            pos++;
        }
        size_t line_end = pos;
        if (pos < out_len && buf[pos] == '\n') {
            pos++;
        }
        size_t lead = 0U;
        while (line_start + lead < line_end && buf[line_start + lead] == ' ') {
            lead++;
        }
        const char *text = buf + line_start + lead;
        size_t tlen = line_end - (line_start + lead);
        while (tlen > 0U && (text[tlen - 1U] == ' ' || text[tlen - 1U] == '\t' || text[tlen - 1U] == '\r')) {
            tlen--;
        }
        if (in_loc && lead <= loc_indent) {
            in_loc = false;
        }
        if (tlen == 19U && memcmp(text, "* #source_location:", 19U) == 0) {
            in_loc = true;
            loc_indent = lead;
            cur_fn[0] = '\0';
            stmt_indent = lead;
            continue;
        }
        if (in_loc && tlen > 12U && memcmp(text, "* function: ", 12U) == 0) {
            size_t copy = tlen - 12U;
            if (copy >= sizeof cur_fn) {
                copy = sizeof cur_fn - 1U;
            }
            memcpy(cur_fn, text + 12U, copy);
            cur_fn[copy] = '\0';
            continue;
        }
        if (tlen == 16U && memcmp(text, "* statement: asm", 16U) == 0) {
            bool reachable = (cur_fn[0] == '\0');
            if (!reachable) {
                for (uint32_t i = 0U; i < fn_count; i++) {
                    if (g_fn_visited[i] && strcmp(g_fn_names[i], cur_fn) == 0) {
                        reachable = true;
                        break;
                    }
                }
            }
            if (reachable && (lead == stmt_indent || cur_fn[0] != '\0')) {
                (void)snprintf(g_guard_error, sizeof g_guard_error, "inline assembly in function %s",
                               cur_fn[0] != '\0' ? cur_fn : "<unknown>");
                *error = g_guard_error;
                return false;
            }
        }
    }
    return true;
}

static bool check_parse_tree_asm(const promise_opts_t *opts, uint32_t fn_count, const char **error, char *err_out,
                                 size_t err_cap) {
    if (!check_parse_tree_file(opts, fn_count, error, err_out, err_cap)) {
        return false;
    }
    const promise_source_list_t *sources = promise_sources_active();
    for (uint32_t i = 0U; i < sources->count; i++) {
        promise_opts_t one = *opts;
        one.input_path = sources->items[i].file_path;
        if (!check_parse_tree_file(&one, fn_count, error, err_out, err_cap)) {
            return false;
        }
    }
    return true;
}

bool promise_check_goto_assumes(const promise_opts_t *opts, const char *entry_fn, uint32_t expected_assumes,
                                const char **error, char *err_out, size_t err_cap) {
    static char *argv[200];
    int argc = 0;
    argv[argc++] = (char *)opts->cbmc_path;
    argv[argc++] = (char *)"--c17";
    argv[argc++] = (char *)"--arch";
    argv[argc++] = (char *)opts->arch;
    argv[argc++] = (char *)"--no-self-loops-to-assumptions";
    argv[argc++] = (char *)"--function";
    argv[argc++] = (char *)entry_fn;
    argv[argc++] = (char *)"--bounds-check";
    argv[argc++] = (char *)"--pointer-check";
    argv[argc++] = (char *)"--pointer-overflow-check";
    argv[argc++] = (char *)"--signed-overflow-check";
    argv[argc++] = (char *)"--unsigned-overflow-check";
    argv[argc++] = (char *)"--conversion-check";
    argv[argc++] = (char *)"--div-by-zero-check";
    argv[argc++] = (char *)"--undefined-shift-check";
    argv[argc++] = (char *)"--memory-leak-check";
    argv[argc++] = (char *)"--show-goto-functions";
    argv[argc++] = (char *)"--json-ui";
    argc = promise_inputs_append(argv, argc, opts->input_path);
    argv[argc] = NULL;

    int exit_code = -1;
    size_t out_len = 0U;
    promise_call_status_t st = promise_cbmc_run_args(opts->cbmc_path, argv, opts->cbmc_env, &exit_code, &out_len, true,
                                                     error, err_out, err_cap);
    if (st != PROMISE_CALL_OK) {
        return false;
    }
    if (exit_code != 0) {
        *error = "prover failed to inspect goto functions";
        return false;
    }
    json_doc_t doc;
    if (!json_parse(promise_stdout_buf(), out_len, &doc)) {
        *error = json_last_error();
        return false;
    }
    if (!promise_cbmc_check_messages(&doc, error)) {
        return false;
    }
    uint32_t fns_id = find_top_field(&doc, "functions");
    const json_node_t *fns = json_get(&doc, fns_id);
    if (fns == NULL || fns->kind != JSON_ARRAY) {
        *error = "prover output missing functions array";
        return false;
    }
    uint32_t fn_count = 0U;
    for (uint32_t fn = fns->first_child; fn != JSON_NONE; fn = json_get(&doc, fn)->next_sibling) {
        if (fn_count >= GUARD_GOTO_FN_MAX) {
            *error = "too many functions in goto program";
            return false;
        }
        uint32_t fname_id = json_obj_find(&doc, fn, "name");
        const json_node_t *fnn = json_get(&doc, fname_id);
        if (fnn == NULL || fnn->kind != JSON_STRING) {
            continue;
        }
        (void)json_copy_string(&doc, fnn->val_off, fnn->val_len, g_fn_names[fn_count], PROMISE_PROP_MAX);
        g_fn_nodes[fn_count] = fn;
        g_fn_visited[fn_count] = false;
        fn_count++;
    }
    uint32_t qhead = 0U;
    uint32_t qtail = 0U;
    enqueue_fn(fn_count, entry_fn, &qtail);
    if (qtail == 0U) {
        *error = "harness entry function missing from goto program";
        return false;
    }
    while (qhead < qtail) {
        uint32_t idx = g_fn_queue[qhead++];
        if (!audit_fn_assumes(&doc, idx, entry_fn, expected_assumes, fn_count, &qtail, error)) {
            return false;
        }
    }
    if (!check_parse_tree_asm(opts, fn_count, error, err_out, err_cap)) {
        return false;
    }
    return true;
}

bool promise_guard_check_tokens(const char **error) {
    if (g_src_a != NULL && !promise_check_no_asm_tokens(g_src_a, g_len_a, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_b != NULL && !promise_check_no_asm_tokens(g_src_b, g_len_b, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_a != NULL && !promise_check_reserved_allowlist(g_src_a, g_len_a, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_b != NULL && !promise_check_reserved_allowlist(g_src_b, g_len_b, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_a != NULL && !promise_check_attributes(g_src_a, g_len_a, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_b != NULL && !promise_check_attributes(g_src_b, g_len_b, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_a != NULL && !promise_check_type_words(g_src_a, g_len_a, g_cmp_sys, error)) {
        return false;
    }
    if (g_src_b != NULL && !promise_check_type_words(g_src_b, g_len_b, g_cmp_sys, error)) {
        return false;
    }
    return true;
}

bool promise_write_temp_file(const char *data, size_t len, char out_path[PROMISE_PATH_MAX], const char **error) {
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    int wrote = snprintf(out_path, PROMISE_PATH_MAX, "%s/promise_run_XXXXXX.i", tmpdir);
    if (wrote < 0 || (size_t)wrote >= PROMISE_PATH_MAX) {
        *error = "temporary path too long";
        return false;
    }
    int fd = mkstemps(out_path, 2);
    if (fd < 0) {
        *error = "cannot create temporary file";
        return false;
    }
    size_t off = 0U;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n <= 0) {
            (void)close(fd);
            (void)unlink(out_path);
            *error = "cannot write temporary file";
            return false;
        }
        off += (size_t)n;
    }
    if (close(fd) != 0) {
        (void)unlink(out_path);
        *error = "cannot close temporary file";
        return false;
    }
    return true;
}
