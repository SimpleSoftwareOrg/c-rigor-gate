/* Two-pass token-level alpha-renamer for preprocessed C17 promise files.
 *
 * Pass 1 scans system headers to protect system identifiers (like size_t, uint64_t, memcpy)
 * and scans non-system sections to collect every user-declared tag (struct/union/enum) and
 * ordinary identifier (functions, variables, typedefs, enum constants).
 * Pass 2 emits the file with user identifiers prefixed while leaving struct/union member names,
 * member accesses (., ->), offsetof members, goto labels, literals, keywords, and built-ins intact. */
#include "rename.h"

#include "system_path.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char names[PROMISE_RENAME_IDENTS_MAX][PROMISE_NAME_MAX];
    uint32_t count;
} ident_set_t;

typedef enum {
    BLK_FILE = 0,
    BLK_STRUCT,
    BLK_ENUM,
    BLK_FN,
    BLK_INIT
} blk_kind_t;

typedef struct {
    blk_kind_t kind;
    bool saw_type;
    bool enum_expect_name;
    int field_expr_depth;
    bool in_bitfield;
    int fnptr_paren_depth;
} blk_frame_t;

typedef struct {
    char path[PROMISE_PATH_MAX];
    bool is_sys;
    bool skipping;
} sys_frame_t;

typedef enum {
    TOK_EOF = 0,
    TOK_WS,
    TOK_LINE_DIR,
    TOK_OTHER_DIR,
    TOK_IDENT,
    TOK_NUMBER,
    TOK_STRING,
    TOK_CHAR,
    TOK_PUNCT
} tok_kind_t;

typedef struct {
    tok_kind_t kind;
    size_t off;
    size_t len;
} tok_t;

typedef struct {
    const char *src;
    size_t len;
    size_t pos;
    bool at_line_start;
} lexer_t;

typedef struct {
    char path[PROMISE_PATH_MAX];
    bool flag_enter;
    bool flag_return;
    bool flag_sys;
} line_dir_t;

static ident_set_t g_sys_tags;
static ident_set_t g_sys_ord;
static ident_set_t g_user_tags;
static ident_set_t g_user_ord;

#define SYS_SPANS_MAX 1024U

typedef struct {
    char path[PROMISE_PATH_MAX];
    size_t start;
    size_t end;
} sys_span_t;

static sys_span_t g_old_spans[SYS_SPANS_MAX];
static sys_span_t g_new_spans[SYS_SPANS_MAX];

void promise_sys_state_init(promise_sys_state_t *state) {
    memset(state, 0, sizeof *state);
}

static bool sys_is_verified(const promise_sys_state_t *sys, const char *path) {
    for (uint32_t i = 0U; i < sys->verified_count; i++) {
        if (strcmp(sys->verified[i], path) == 0) {
            return true;
        }
    }
    return false;
}

bool promise_sys_is_verified(const promise_sys_state_t *sys, const char *path) {
    return sys_is_verified(sys, path);
}

static bool sys_add_verified(promise_sys_state_t *sys, const char *path) {
    if (sys_is_verified(sys, path)) {
        return true;
    }
    if (sys->verified_count >= PROMISE_RENAME_HEADERS_MAX) {
        return false;
    }
    (void)snprintf(sys->verified[sys->verified_count++], PROMISE_PATH_MAX, "%s", path);
    return true;
}

static bool sys_has(const promise_sys_state_t *sys, const char *path) {
    for (uint32_t i = 0U; i < sys->count; i++) {
        if (strcmp(sys->items[i], path) == 0) {
            return true;
        }
    }
    return false;
}

static bool sys_add(promise_sys_state_t *sys, const char *path) {
    if (sys_has(sys, path)) {
        return true;
    }
    if (sys->count >= PROMISE_RENAME_HEADERS_MAX) {
        return false;
    }
    (void)snprintf(sys->items[sys->count++], PROMISE_PATH_MAX, "%s", path);
    return true;
}

bool promise_outbuf_append(promise_outbuf_t *out, const char *data, size_t len) {
    if (out->overflow || len > out->cap - out->len) {
        out->overflow = true;
        return false;
    }
    if (len > 0U) {
        memcpy(out->buf + out->len, data, len);
        out->len += len;
    }
    return true;
}

bool promise_outbuf_puts(promise_outbuf_t *out, const char *str) {
    return promise_outbuf_append(out, str, strlen(str));
}

bool promise_outbuf_printf(promise_outbuf_t *out, const char *fmt, ...) {
    if (out->overflow || out->len >= out->cap) {
        out->overflow = true;
        return false;
    }
    va_list args;
    va_start(args, fmt);
    int wrote = vsnprintf(out->buf + out->len, out->cap - out->len, fmt, args);
    va_end(args);
    if (wrote < 0 || (size_t)wrote >= out->cap - out->len) {
        out->overflow = true;
        return false;
    }
    out->len += (size_t)wrote;
    return true;
}

static bool set_has(const ident_set_t *set, const char *name, size_t len) {
    if (len == 0U || len >= PROMISE_NAME_MAX) {
        return false;
    }
    for (uint32_t i = 0U; i < set->count; i++) {
        if (strlen(set->names[i]) == len && memcmp(set->names[i], name, len) == 0) {
            return true;
        }
    }
    return false;
}

static bool set_add(ident_set_t *set, const char *name, size_t len, const char **error) {
    if (len == 0U || len >= PROMISE_NAME_MAX) {
        *error = "identifier exceeds maximum length";
        return false;
    }
    if (set_has(set, name, len)) {
        return true;
    }
    if (set->count >= PROMISE_RENAME_IDENTS_MAX) {
        *error = "too many identifiers in promise file";
        return false;
    }
    char *slot = set->names[set->count++];
    memcpy(slot, name, len);
    slot[len] = '\0';
    return true;
}

static bool tok_eq(const char *src, tok_t tok, const char *word) {
    size_t wlen = strlen(word);
    return tok.len == wlen && memcmp(src + tok.off, word, wlen) == 0;
}

static bool tok_starts_with(const char *src, tok_t tok, const char *prefix) {
    size_t plen = strlen(prefix);
    return tok.len >= plen && memcmp(src + tok.off, prefix, plen) == 0;
}

static bool is_ident_start(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
}

static bool is_ident_char(char ch) {
    return is_ident_start(ch) || (ch >= '0' && ch <= '9');
}

static bool is_special_ident(const char *src, tok_t tok) {
    static const char *const words[] = {
        "auto",           "break",         "case",          "char",          "const",
        "continue",       "default",       "do",            "double",        "else",
        "enum",           "extern",        "float",         "for",           "goto",
        "if",             "inline",        "int",           "long",          "register",
        "restrict",       "return",        "short",         "signed",        "sizeof",
        "static",         "struct",        "switch",        "typedef",       "union",
        "unsigned",       "void",          "volatile",      "while",         "_Alignas",
        "_Alignof",       "_Atomic",       "_Bool",         "_Complex",      "_Generic",
        "_Imaginary",     "_Noreturn",     "_Static_assert","_Thread_local", "__extension__",
        "__attribute__",  "__attribute",   "__typeof__",    "__typeof",      "__alignof__",
        "__alignof",      "__asm__",       "__asm",         "__inline__",    "__inline",
        "__const__",      "__const",       "__restrict__",  "__restrict",    "__volatile__",
        "__volatile",     "__signed__",    "__signed",      "__int128",      "__int128_t",
        "__uint128_t",    "__float128",    "_Float128",     "__auto_type",   "__label__",
        "__func__",       "__FUNCTION__",  "__PRETTY_FUNCTION__"
    };
    if (tok_starts_with(src, tok, "__CPROVER_") || tok_starts_with(src, tok, "__builtin_")) {
        return true;
    }
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; i++) {
        if (tok_eq(src, tok, words[i])) {
            return true;
        }
    }
    return false;
}

static bool is_type_keyword(const char *src, tok_t tok) {
    static const char *const types[] = {
        "void",     "char",      "short",    "int",      "long",     "float",
        "double",   "signed",    "unsigned", "_Bool",    "_Complex", "_Imaginary",
        "__int128", "__int128_t","__uint128_t","__float128","_Float128","__typeof__",
        "__typeof", "__auto_type","__signed__", "__signed"
    };
    for (size_t i = 0U; i < sizeof types / sizeof types[0]; i++) {
        if (tok_eq(src, tok, types[i])) {
            return true;
        }
    }
    return false;
}

static bool is_qual_keyword(const char *src, tok_t tok) {
    static const char *const quals[] = {
        "const",     "volatile",   "restrict",  "_Atomic",    "__const__",
        "__const",   "__volatile__","__volatile","__restrict__","__restrict"
    };
    for (size_t i = 0U; i < sizeof quals / sizeof quals[0]; i++) {
        if (tok_eq(src, tok, quals[i])) {
            return true;
        }
    }
    return false;
}

static bool is_attr_keyword(const char *src, tok_t tok) {
    return tok_eq(src, tok, "__attribute__") || tok_eq(src, tok, "__attribute") ||
           tok_eq(src, tok, "_Alignas") || tok_eq(src, tok, "_Static_assert") ||
           tok_eq(src, tok, "__asm__") || tok_eq(src, tok, "__asm");
}

static void skip_quoted(lexer_t *lex, char quote) {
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

static tok_t next_tok(lexer_t *lex) {
    tok_t tok = {TOK_EOF, lex->pos, 0U};
    if (lex->pos >= lex->len) {
        return tok;
    }
    char ch = lex->src[lex->pos];
    if (lex->at_line_start && ch == '#') {
        size_t start = lex->pos;
        while (lex->pos < lex->len && lex->src[lex->pos] != '\n') {
            if (lex->src[lex->pos] == '\\' && lex->pos + 1U < lex->len && lex->src[lex->pos + 1U] == '\n') {
                lex->pos += 2U;
            } else {
                lex->pos++;
            }
        }
        if (lex->pos < lex->len && lex->src[lex->pos] == '\n') {
            lex->pos++;
        }
        tok.off = start;
        tok.len = lex->pos - start;
        size_t scan = start + 1U;
        while (scan < lex->pos && (lex->src[scan] == ' ' || lex->src[scan] == '\t')) {
            scan++;
        }
        tok.kind = (scan < lex->pos && lex->src[scan] >= '0' && lex->src[scan] <= '9') ? TOK_LINE_DIR : TOK_OTHER_DIR;
        lex->at_line_start = true;
        return tok;
    }
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v') {
        size_t start = lex->pos;
        bool saw_nl = false;
        while (lex->pos < lex->len) {
            char ws = lex->src[lex->pos];
            if (ws == '\n') {
                saw_nl = true;
                lex->pos++;
            } else if (ws == ' ' || ws == '\t' || ws == '\r' || ws == '\f' || ws == '\v') {
                lex->pos++;
            } else {
                break;
            }
        }
        tok.kind = TOK_WS;
        tok.off = start;
        tok.len = lex->pos - start;
        if (saw_nl) {
            lex->at_line_start = true;
        }
        return tok;
    }
    lex->at_line_start = false;
    size_t str_skip = 0U;
    if (starts_string_prefix(lex->src, lex->len, lex->pos, &str_skip)) {
        size_t start = lex->pos;
        lex->pos += str_skip;
        char quote = lex->src[lex->pos];
        skip_quoted(lex, quote);
        tok.kind = (quote == '"') ? TOK_STRING : TOK_CHAR;
        tok.off = start;
        tok.len = lex->pos - start;
        return tok;
    }
    if (ch == '"' || ch == '\'') {
        size_t start = lex->pos;
        skip_quoted(lex, ch);
        tok.kind = (ch == '"') ? TOK_STRING : TOK_CHAR;
        tok.off = start;
        tok.len = lex->pos - start;
        return tok;
    }
    if (is_ident_start(ch)) {
        size_t start = lex->pos;
        while (lex->pos < lex->len && is_ident_char(lex->src[lex->pos])) {
            lex->pos++;
        }
        tok.kind = TOK_IDENT;
        tok.off = start;
        tok.len = lex->pos - start;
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
        tok.kind = TOK_NUMBER;
        tok.off = start;
        tok.len = lex->pos - start;
        return tok;
    }
    size_t start = lex->pos;
    if (ch == '-' && lex->pos + 1U < lex->len && lex->src[lex->pos + 1U] == '>') {
        lex->pos += 2U;
    } else if (ch == '.' && lex->pos + 2U < lex->len && lex->src[lex->pos + 1U] == '.' &&
               lex->src[lex->pos + 2U] == '.') {
        lex->pos += 3U;
    } else {
        lex->pos += 1U;
    }
    tok.kind = TOK_PUNCT;
    tok.off = start;
    tok.len = lex->pos - start;
    return tok;
}

static tok_t peek_sig_tok(const lexer_t *lex) {
    lexer_t copy = *lex;
    for (;;) {
        tok_t tok = next_tok(&copy);
        if (tok.kind == TOK_EOF || tok.kind == TOK_IDENT || tok.kind == TOK_NUMBER || tok.kind == TOK_STRING ||
            tok.kind == TOK_CHAR || tok.kind == TOK_PUNCT) {
            return tok;
        }
    }
}

static bool parse_line_dir(const char *src, tok_t tok, line_dir_t *out) {
    memset(out, 0, sizeof *out);
    size_t i = tok.off;
    size_t end = tok.off + tok.len;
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

static bool collect_sys_spans(const char *src, size_t len, sys_span_t *spans, uint32_t *out_count,
                              const char **error) {
    lexer_t lex = {src, len, 0U, true};
    uint32_t depth = 0U;
    uint64_t levels = 0U;
    bool in_cand = false;
    size_t cand_start = 0U;
    char cand_path[PROMISE_PATH_MAX];
    uint32_t count = 0U;
    for (;;) {
        tok_t tok = next_tok(&lex);
        if (tok.kind == TOK_EOF) {
            break;
        }
        if (tok.kind != TOK_LINE_DIR) {
            continue;
        }
        line_dir_t dir;
        if (!parse_line_dir(src, tok, &dir)) {
            continue;
        }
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
        bool system = dir.flag_sys && (levels & 1U) != 0U;
        if (in_cand && !system) {
            if (count >= SYS_SPANS_MAX) {
                *error = "too many system header spans";
                return false;
            }
            sys_span_t *sp = &spans[count++];
            (void)snprintf(sp->path, sizeof sp->path, "%s", cand_path);
            sp->start = cand_start;
            sp->end = tok.off;
        } else if (!in_cand && system) {
            cand_start = tok.off + tok.len;
            (void)snprintf(cand_path, sizeof cand_path, "%s", dir.path);
        }
        in_cand = system;
    }
    *out_count = count;
    return true;
}

bool promise_sys_compute_shared(const char *old_src, size_t old_len, const char *new_src, size_t new_len,
                                promise_sys_state_t *sys, const char **error) {
    uint32_t old_count = 0U;
    uint32_t new_count = 0U;
    if (!collect_sys_spans(old_src, old_len, g_old_spans, &old_count, error)) {
        return false;
    }
    if (!collect_sys_spans(new_src, new_len, g_new_spans, &new_count, error)) {
        return false;
    }
    for (uint32_t i = 0U; i < old_count; i++) {
        const char *path = g_old_spans[i].path;
        if (sys_is_verified(sys, path)) {
            continue;
        }
        bool seen_before = false;
        for (uint32_t p = 0U; p < i; p++) {
            if (strcmp(g_old_spans[p].path, path) == 0) {
                seen_before = true;
                break;
            }
        }
        if (seen_before) {
            continue;
        }
        uint32_t old_k = 0U;
        uint32_t new_k = 0U;
        bool equal = true;
        while (equal) {
            uint32_t oi = UINT32_MAX;
            uint32_t ni = UINT32_MAX;
            uint32_t seen = 0U;
            for (uint32_t a = 0U; a < old_count; a++) {
                if (strcmp(g_old_spans[a].path, path) == 0) {
                    if (seen == old_k) {
                        oi = a;
                        break;
                    }
                    seen++;
                }
            }
            seen = 0U;
            for (uint32_t b = 0U; b < new_count; b++) {
                if (strcmp(g_new_spans[b].path, path) == 0) {
                    if (seen == new_k) {
                        ni = b;
                        break;
                    }
                    seen++;
                }
            }
            if (oi == UINT32_MAX && ni == UINT32_MAX) {
                break;
            }
            if (oi == UINT32_MAX || ni == UINT32_MAX) {
                equal = false;
                break;
            }
            size_t olen = g_old_spans[oi].end - g_old_spans[oi].start;
            size_t nlen = g_new_spans[ni].end - g_new_spans[ni].start;
            if (olen != nlen || memcmp(old_src + g_old_spans[oi].start, new_src + g_new_spans[ni].start, olen) != 0) {
                equal = false;
                break;
            }
            old_k++;
            new_k++;
        }
        if (equal && old_k > 0U && !sys_add_verified(sys, path)) {
            *error = "too many verified system headers";
            return false;
        }
    }
    return true;
}

static void update_sys_stack(const line_dir_t *dir, bool skip_seen_sys, bool record_seen_sys, promise_sys_state_t *sys,
                             sys_frame_t *stack, uint32_t *depth, bool *in_sys, bool *skipping) {
    if (dir->flag_enter && *depth < 64U) {
        bool parent_sys = (*depth > 0U) ? stack[*depth - 1U].is_sys : false;
        bool parent_skip = (*depth > 0U) ? stack[*depth - 1U].skipping : false;
        bool is_sys_here = dir->flag_sys && (parent_sys || sys_is_verified(sys, dir->path));
        bool skip_here = is_sys_here && (parent_skip || (skip_seen_sys && is_sys_here && sys_has(sys, dir->path)));
        sys_frame_t *frame = &stack[(*depth)++];
        (void)snprintf(frame->path, PROMISE_PATH_MAX, "%s", dir->path);
        frame->is_sys = is_sys_here;
        frame->skipping = skip_here;
        *in_sys = is_sys_here;
        *skipping = skip_here;
    } else if (dir->flag_return && *depth > 0U) {
        sys_frame_t *popped = &stack[--(*depth)];
        if (record_seen_sys && popped->is_sys && !popped->skipping) {
            (void)sys_add(sys, popped->path);
        }
    }
    if (!dir->flag_enter) {
        *in_sys = dir->flag_sys && *depth > 0U && stack[*depth - 1U].is_sys;
        *skipping = *in_sys && stack[*depth - 1U].skipping;
    }
}

static bool collect_pass(const char *src, size_t len, promise_sys_state_t *sys, const char **error) {
    memset(&g_sys_tags, 0, sizeof g_sys_tags);
    memset(&g_sys_ord, 0, sizeof g_sys_ord);
    memset(&g_user_tags, 0, sizeof g_user_tags);
    memset(&g_user_ord, 0, sizeof g_user_ord);

    lexer_t lex = {src, len, 0U, true};
    sys_frame_t sys_stack[64];
    uint32_t sys_depth = 0U;
    bool in_sys = false;
    bool skipping = false;

    blk_frame_t blk[64];
    uint32_t blk_depth = 0U;
    blk[0].kind = BLK_FILE;
    blk[0].saw_type = false;
    blk[0].enum_expect_name = false;
    blk[0].field_expr_depth = 0;
    blk[0].in_bitfield = false;
    blk[0].fnptr_paren_depth = -1;

    int paren_depth = 0;
    int bracket_depth = 0;
    int skip_paren_from = -1;
    bool fnptr_decl_paren = false;
    bool in_init = false;
    bool pending_tag_kw = false;
    blk_kind_t pending_brace_kind = BLK_FN;
    bool prev_was_tag_after_kw = false;
    bool saw_eq_before_brace = false;
    tok_t prev_sig = {TOK_EOF, 0U, 0U};

    for (;;) {
        tok_t tok = next_tok(&lex);
        if (tok.kind == TOK_EOF) {
            break;
        }
        if (tok.kind == TOK_WS || tok.kind == TOK_OTHER_DIR) {
            continue;
        }
        if (tok.kind == TOK_LINE_DIR) {
            line_dir_t dir;
            if (parse_line_dir(src, tok, &dir)) {
                update_sys_stack(&dir, false, false, sys, sys_stack, &sys_depth, &in_sys, &skipping);
            }
            continue;
        }
        blk_frame_t *cur = &blk[blk_depth];
        if (in_sys) {
            if (tok.kind == TOK_IDENT) {
                if (tok_eq(src, tok, "memcpy")) {
                    sys->has_memcpy_decl = true;
                }
                if (pending_tag_kw && !is_special_ident(src, tok)) {
                    if (!set_add(&g_sys_tags, src + tok.off, tok.len, error)) {
                        return false;
                    }
                    pending_tag_kw = false;
                } else if (!is_special_ident(src, tok) && cur->kind == BLK_ENUM && cur->enum_expect_name) {
                    if (!set_add(&g_sys_ord, src + tok.off, tok.len, error)) {
                        return false;
                    }
                    cur->enum_expect_name = false;
                } else if (!is_special_ident(src, tok) && cur->kind == BLK_FILE && paren_depth == 0 &&
                           bracket_depth == 0) {
                    if (!set_add(&g_sys_ord, src + tok.off, tok.len, error)) {
                        return false;
                    }
                }
            }
        }
        if (!in_sys && tok.kind == TOK_IDENT) {
            if (pending_tag_kw) {
                if (!is_special_ident(src, tok) && !set_has(&g_sys_tags, src + tok.off, tok.len)) {
                    if (!set_add(&g_user_tags, src + tok.off, tok.len, error)) {
                        return false;
                    }
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = true;
                prev_sig = tok;
                continue;
            }
            if (cur->kind == BLK_ENUM && cur->enum_expect_name && !is_special_ident(src, tok)) {
                if (!set_has(&g_sys_ord, src + tok.off, tok.len)) {
                    if (!set_add(&g_user_ord, src + tok.off, tok.len, error)) {
                        return false;
                    }
                }
                cur->enum_expect_name = false;
                prev_sig = tok;
                continue;
            }
            if (cur->kind == BLK_FILE && !in_init && skip_paren_from < 0 && bracket_depth == 0 &&
                !is_special_ident(src, tok)) {
                bool is_decl_name = (paren_depth == 0) || (fnptr_decl_paren && paren_depth == 1);
                if (is_decl_name && !set_has(&g_sys_ord, src + tok.off, tok.len)) {
                    if (is_attr_keyword(src, tok)) {
                        skip_paren_from = paren_depth;
                    } else if (!set_add(&g_user_ord, src + tok.off, tok.len, error)) {
                        return false;
                    }
                }
            }
        }
        if (tok.kind == TOK_IDENT && is_attr_keyword(src, tok) && skip_paren_from < 0) {
            skip_paren_from = paren_depth;
        }
        if (tok.kind == TOK_IDENT && (tok_eq(src, tok, "struct") || tok_eq(src, tok, "union"))) {
            pending_tag_kw = true;
            pending_brace_kind = BLK_STRUCT;
            prev_was_tag_after_kw = false;
        } else if (tok.kind == TOK_IDENT && tok_eq(src, tok, "enum")) {
            pending_tag_kw = true;
            pending_brace_kind = BLK_ENUM;
            prev_was_tag_after_kw = false;
        } else {
            if (tok.kind == TOK_PUNCT && tok_eq(src, tok, "{")) {
                blk_kind_t next_kind = BLK_FN;
                if (pending_tag_kw || prev_was_tag_after_kw) {
                    next_kind = pending_brace_kind;
                } else if (saw_eq_before_brace || cur->kind == BLK_INIT) {
                    next_kind = BLK_INIT;
                } else if (cur->kind == BLK_FILE) {
                    next_kind = BLK_FN;
                }
                if (blk_depth + 1U < 64U) {
                    blk_frame_t *nf = &blk[++blk_depth];
                    nf->kind = next_kind;
                    nf->saw_type = false;
                    nf->enum_expect_name = (next_kind == BLK_ENUM);
                    nf->field_expr_depth = 0;
                    nf->in_bitfield = false;
                    nf->fnptr_paren_depth = -1;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
                saw_eq_before_brace = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, "}")) {
                if (blk_depth > 0U) {
                    blk_depth--;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
                saw_eq_before_brace = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, "(")) {
                tok_t nxt = peek_sig_tok(&lex);
                if (skip_paren_from < 0 && cur->kind == BLK_FILE && paren_depth == 0 && !in_init) {
                    if (nxt.kind == TOK_PUNCT && tok_eq(src, nxt, "*")) {
                        fnptr_decl_paren = true;
                    } else {
                        skip_paren_from = 0;
                    }
                }
                paren_depth++;
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, ")")) {
                if (paren_depth > 0) {
                    paren_depth--;
                }
                if (skip_paren_from == paren_depth) {
                    skip_paren_from = -1;
                }
                if (paren_depth == 0) {
                    fnptr_decl_paren = false;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, "[")) {
                bracket_depth++;
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, "]")) {
                if (bracket_depth > 0) {
                    bracket_depth--;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, "=")) {
                if (cur->kind == BLK_FILE && paren_depth == 0 && bracket_depth == 0) {
                    in_init = true;
                    saw_eq_before_brace = true;
                } else if (cur->kind == BLK_ENUM) {
                    cur->enum_expect_name = false;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, ",")) {
                if (cur->kind == BLK_FILE && paren_depth == 0 && bracket_depth == 0) {
                    in_init = false;
                    saw_eq_before_brace = false;
                } else if (cur->kind == BLK_ENUM) {
                    cur->enum_expect_name = true;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else if (tok.kind == TOK_PUNCT && tok_eq(src, tok, ";")) {
                if (cur->kind == BLK_FILE && paren_depth == 0 && bracket_depth == 0) {
                    in_init = false;
                    saw_eq_before_brace = false;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            } else {
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
                if (!(tok.kind == TOK_PUNCT && tok_eq(src, tok, "*")) && cur->kind == BLK_FILE) {
                    saw_eq_before_brace = false;
                }
            }
        }
        prev_sig = tok;
        (void)prev_sig;
    }
    return true;
}

static bool emit_ident_prefixed(promise_outbuf_t *out, const char *prefix, const char *src, tok_t tok) {
    return promise_outbuf_puts(out, prefix) && promise_outbuf_append(out, src + tok.off, tok.len);
}

static bool emit_pass(const char *src, size_t len, const char *prefix, bool skip_seen_sys, promise_sys_state_t *sys,
                      promise_outbuf_t *out, const char **error) {
    lexer_t lex = {src, len, 0U, true};
    sys_frame_t sys_stack[64];
    uint32_t sys_depth = 0U;
    bool in_sys = false;
    bool skipping = false;

    blk_frame_t blk[64];
    uint32_t blk_depth = 0U;
    blk[0].kind = BLK_FILE;
    blk[0].saw_type = false;
    blk[0].enum_expect_name = false;
    blk[0].field_expr_depth = 0;
    blk[0].in_bitfield = false;
    blk[0].fnptr_paren_depth = -1;

    int paren_depth = 0;
    int offsetof_depth = -1;
    bool offsetof_after_comma = false;
    bool pending_tag_kw = false;
    bool prev_was_tag_after_kw = false;
    blk_kind_t pending_brace_kind = BLK_FN;
    bool saw_eq_before_brace = false;
    bool at_stmt_start = true;
    tok_t prev_sig = {TOK_EOF, 0U, 0U};

    for (;;) {
        tok_t tok = next_tok(&lex);
        if (tok.kind == TOK_EOF) {
            break;
        }
        if (tok.kind == TOK_LINE_DIR) {
            line_dir_t dir;
            if (parse_line_dir(src, tok, &dir)) {
                update_sys_stack(&dir, skip_seen_sys, !skip_seen_sys, sys, sys_stack, &sys_depth, &in_sys, &skipping);
                if (!skipping) {
                    if (!promise_outbuf_puts(out, "\n")) {
                        *error = "combined file exceeds buffer limit";
                        return false;
                    }
                    if (!promise_outbuf_append(out, src + tok.off, tok.len)) {
                        *error = "combined file exceeds buffer limit";
                        return false;
                    }
                }
            }
            continue;
        }
        if (skipping) {
            continue;
        }
        if (in_sys || tok.kind == TOK_WS || tok.kind == TOK_OTHER_DIR || tok.kind == TOK_NUMBER ||
            tok.kind == TOK_STRING || tok.kind == TOK_CHAR) {
            if (!promise_outbuf_append(out, src + tok.off, tok.len)) {
                *error = "combined file exceeds buffer limit";
                return false;
            }
            if (tok.kind == TOK_NUMBER || tok.kind == TOK_STRING || tok.kind == TOK_CHAR) {
                prev_sig = tok;
                at_stmt_start = false;
                pending_tag_kw = false;
                prev_was_tag_after_kw = false;
            }
            continue;
        }

        blk_frame_t *cur = &blk[blk_depth];
        if (tok.kind == TOK_IDENT) {
            bool do_rename_tag = false;
            bool do_rename_ord = false;
            bool was_tag_ident = pending_tag_kw;
            bool is_member_ctx = (prev_sig.kind == TOK_PUNCT &&
                                  (tok_eq(src, prev_sig, ".") || tok_eq(src, prev_sig, "->")));
            bool is_goto_lbl = (prev_sig.kind == TOK_IDENT && tok_eq(src, prev_sig, "goto"));
            bool is_offsetof_member = (offsetof_depth >= 0 && offsetof_after_comma && paren_depth == offsetof_depth + 1);
            bool is_label_def = false;
            if (cur->kind == BLK_FN && at_stmt_start && !is_special_ident(src, tok)) {
                tok_t nxt = peek_sig_tok(&lex);
                if (nxt.kind == TOK_PUNCT && tok_eq(src, nxt, ":")) {
                    is_label_def = true;
                }
            }
            if (tok_eq(src, tok, "__builtin_offsetof")) {
                offsetof_depth = paren_depth;
                offsetof_after_comma = false;
            } else if (pending_tag_kw) {
                if (set_has(&g_user_tags, src + tok.off, tok.len)) {
                    do_rename_tag = true;
                }
                pending_tag_kw = false;
                prev_was_tag_after_kw = true;
                if (cur->kind == BLK_STRUCT) {
                    cur->saw_type = true;
                }
            } else if (is_member_ctx || is_goto_lbl || is_offsetof_member || is_label_def) {
                /* keep verbatim */
            } else if (cur->kind == BLK_STRUCT && cur->field_expr_depth == 0 && !cur->in_bitfield) {
                if (!cur->saw_type) {
                    if (is_type_keyword(src, tok)) {
                        cur->saw_type = true;
                    } else if (is_qual_keyword(src, tok) || is_attr_keyword(src, tok) ||
                               tok_eq(src, tok, "__extension__")) {
                        /* stay in specifier position */
                    } else if (tok_eq(src, tok, "struct") || tok_eq(src, tok, "union") || tok_eq(src, tok, "enum")) {
                        cur->saw_type = true;
                        pending_tag_kw = true;
                        pending_brace_kind = tok_eq(src, tok, "enum") ? BLK_ENUM : BLK_STRUCT;
                        prev_was_tag_after_kw = false;
                    } else {
                        if (set_has(&g_user_ord, src + tok.off, tok.len)) {
                            do_rename_ord = true;
                        }
                        cur->saw_type = true;
                    }
                } else if (tok_eq(src, tok, "struct") || tok_eq(src, tok, "union") || tok_eq(src, tok, "enum")) {
                    pending_tag_kw = true;
                    pending_brace_kind = tok_eq(src, tok, "enum") ? BLK_ENUM : BLK_STRUCT;
                    prev_was_tag_after_kw = false;
                } else {
                    /* member declarator name: keep verbatim */
                }
            } else if (tok_eq(src, tok, "struct") || tok_eq(src, tok, "union")) {
                pending_tag_kw = true;
                pending_brace_kind = BLK_STRUCT;
                prev_was_tag_after_kw = false;
            } else if (tok_eq(src, tok, "enum")) {
                pending_tag_kw = true;
                pending_brace_kind = BLK_ENUM;
                prev_was_tag_after_kw = false;
            } else if (!is_special_ident(src, tok) && set_has(&g_user_ord, src + tok.off, tok.len)) {
                do_rename_ord = true;
            }
            bool wrote = (do_rename_tag || do_rename_ord) ? emit_ident_prefixed(out, prefix, src, tok)
                                                          : promise_outbuf_append(out, src + tok.off, tok.len);
            if (!wrote) {
                *error = "combined file exceeds buffer limit";
                return false;
            }
            if (!tok_eq(src, tok, "struct") && !tok_eq(src, tok, "union") && !tok_eq(src, tok, "enum") &&
                !was_tag_ident) {
                prev_was_tag_after_kw = false;
            }
            at_stmt_start = false;
            saw_eq_before_brace = false;
            prev_sig = tok;
            continue;
        }

        if (!promise_outbuf_append(out, src + tok.off, tok.len)) {
            *error = "combined file exceeds buffer limit";
            return false;
        }
        if (tok_eq(src, tok, "{")) {
            blk_kind_t next_kind = BLK_FN;
            if (pending_tag_kw || prev_was_tag_after_kw) {
                next_kind = pending_brace_kind;
            } else if (saw_eq_before_brace || cur->kind == BLK_INIT) {
                next_kind = BLK_INIT;
            }
            if (blk_depth + 1U < 64U) {
                blk_frame_t *nf = &blk[++blk_depth];
                nf->kind = next_kind;
                nf->saw_type = false;
                nf->enum_expect_name = (next_kind == BLK_ENUM);
                nf->field_expr_depth = 0;
                nf->in_bitfield = false;
                nf->fnptr_paren_depth = -1;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            saw_eq_before_brace = false;
            at_stmt_start = true;
        } else if (tok_eq(src, tok, "}")) {
            if (blk_depth > 0U) {
                blk_depth--;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            saw_eq_before_brace = false;
            at_stmt_start = true;
        } else if (tok_eq(src, tok, "(")) {
            if (cur->kind == BLK_STRUCT && cur->field_expr_depth == 0) {
                tok_t nxt = peek_sig_tok(&lex);
                if (nxt.kind == TOK_PUNCT && tok_eq(src, nxt, "*")) {
                    cur->fnptr_paren_depth = paren_depth + 1;
                } else {
                    cur->field_expr_depth++;
                }
            } else if (cur->kind == BLK_STRUCT && cur->field_expr_depth > 0) {
                cur->field_expr_depth++;
            }
            paren_depth++;
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            at_stmt_start = false;
        } else if (tok_eq(src, tok, ")")) {
            if (cur->kind == BLK_STRUCT) {
                if (cur->fnptr_paren_depth == paren_depth) {
                    cur->fnptr_paren_depth = -1;
                } else if (cur->field_expr_depth > 0) {
                    cur->field_expr_depth--;
                }
            }
            if (paren_depth > 0) {
                paren_depth--;
            }
            if (offsetof_depth == paren_depth) {
                offsetof_depth = -1;
                offsetof_after_comma = false;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            at_stmt_start = false;
        } else if (tok_eq(src, tok, "[")) {
            if (cur->kind == BLK_STRUCT) {
                cur->field_expr_depth++;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            at_stmt_start = false;
        } else if (tok_eq(src, tok, "]")) {
            if (cur->kind == BLK_STRUCT && cur->field_expr_depth > 0) {
                cur->field_expr_depth--;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            at_stmt_start = false;
        } else if (tok_eq(src, tok, ";")) {
            if (cur->kind == BLK_STRUCT) {
                cur->saw_type = false;
                cur->in_bitfield = false;
                cur->field_expr_depth = 0;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            saw_eq_before_brace = false;
            at_stmt_start = true;
        } else if (tok_eq(src, tok, ",")) {
            if (offsetof_depth >= 0 && paren_depth == offsetof_depth + 1) {
                offsetof_after_comma = true;
            }
            if (cur->kind == BLK_STRUCT && cur->field_expr_depth == 0) {
                cur->in_bitfield = false;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            saw_eq_before_brace = false;
            at_stmt_start = false;
        } else if (tok_eq(src, tok, ":")) {
            if (cur->kind == BLK_STRUCT && cur->field_expr_depth == 0) {
                cur->in_bitfield = true;
            }
            if (cur->kind == BLK_FN) {
                at_stmt_start = true;
            }
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
        } else if (tok_eq(src, tok, "=")) {
            saw_eq_before_brace = true;
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            at_stmt_start = false;
        } else {
            pending_tag_kw = false;
            prev_was_tag_after_kw = false;
            at_stmt_start = false;
            if (!tok_eq(src, tok, "*")) {
                saw_eq_before_brace = false;
            }
        }
        prev_sig = tok;
    }
    return true;
}

bool promise_rename_emit(const char *src, size_t src_len, const char *prefix, bool skip_seen_sys,
                         promise_sys_state_t *sys, promise_outbuf_t *out, const char **error) {
    if (!collect_pass(src, src_len, sys, error)) {
        return false;
    }
    if (!promise_outbuf_puts(out, "\n")) {
        *error = "combined file exceeds buffer limit";
        return false;
    }
    return emit_pass(src, src_len, prefix, skip_seen_sys, sys, out, error);
}
