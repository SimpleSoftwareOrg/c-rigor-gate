#include "source_lex.h"
#include "system_path.h"
#include <stdio.h>
#include <string.h>
enum { SRC_LEX_FILES_MAX = 512 };
typedef struct {
    bool enter;
    bool leave;
    bool system;
} marker_flags_t;
static char g_file_names[SRC_LEX_FILES_MAX][PROMISE_PATH_MAX];
static uint32_t g_file_count;
static char g_marker_path[PROMISE_PATH_MAX];
static bool ident_start(char chr)
{
    return (chr >= 'a' && chr <= 'z') || (chr >= 'A' && chr <= 'Z') || chr == '_';
}
static bool ident_char(char chr)
{
    return ident_start(chr) || (chr >= '0' && chr <= '9');
}
static bool quote_char(char chr)
{
    return chr == '"' || chr == '\'';
}
static bool space_char(char chr)
{
    return chr == ' ' || chr == '\t' || chr == '\r' || chr == '\n' || chr == '\f' || chr == '\v';
}
static bool wide_prefix_char(char chr)
{
    return chr == 'L' || chr == 'u' || chr == 'U';
}
static bool exp_char(char chr)
{
    return chr == 'e' || chr == 'E' || chr == 'p' || chr == 'P';
}
static uint32_t add_file_name(const char *path)
{
    for (uint32_t idx = 0U; idx < g_file_count; idx++) {
        if (strcmp(g_file_names[idx], path) == 0) {
            return idx;
        }
    }
    if (g_file_count >= (uint32_t)SRC_LEX_FILES_MAX) {
        return UINT32_MAX;
    }
    (void)snprintf(g_file_names[g_file_count], PROMISE_PATH_MAX, "%s", path);
    return g_file_count++;
}
void src_lex_init(src_lex_t *lex, const char *text, size_t length, const char *shown_path)
{
    memset(lex, 0, sizeof *lex);
    lex->text = text;
    lex->length = length;
    lex->line = 1U;
    lex->at_line_start = true;
    g_file_count = 1U;
    (void)snprintf(g_file_names[0], PROMISE_PATH_MAX, "%s", shown_path);
    lex->file_id = 0U;
}
const char *src_lex_file(uint32_t file_id)
{
    if (file_id >= g_file_count) {
        return "";
    }
    return g_file_names[file_id];
}
bool src_lex_tok_equals(const src_lex_t *lex, const src_tok_t *tok, const char *word)
{
    size_t length = strlen(word);
    return tok->len == length && memcmp(lex->text + tok->off, word, length) == 0;
}
static size_t skip_quoted(src_lex_t *lex, size_t pos, char quote)
{
    pos++;
    while (pos < lex->length) {
        char chr = lex->text[pos++];
        if (chr == '\\' && pos < lex->length) {
            if (lex->text[pos] == '\n') {
                lex->line++;
            }
            pos++;
        } else if (chr == quote) {
            return pos;
        }
    }
    lex->error = "unterminated literal";
    return pos;
}
static size_t string_prefix_length(const char *text, size_t length, size_t pos)
{
    if (pos + 1U < length && wide_prefix_char(text[pos]) && quote_char(text[pos + 1U])) {
        return 1U;
    }
    if (pos + 2U < length && text[pos] == 'u' && text[pos + 1U] == '8' && quote_char(text[pos + 2U])) {
        return 2U;
    }
    return 0U;
}
static bool skip_line_comment(src_lex_t *lex)
{
    if (lex->pos + 1U >= lex->length || lex->text[lex->pos] != '/' || lex->text[lex->pos + 1U] != '/') {
        return false;
    }
    lex->pos += 2U;
    while (lex->pos < lex->length && lex->text[lex->pos] != '\n') {
        lex->pos++;
    }
    return true;
}
static bool skip_block_comment(src_lex_t *lex)
{
    if (lex->pos + 1U >= lex->length || lex->text[lex->pos] != '/' || lex->text[lex->pos + 1U] != '*') {
        return false;
    }
    lex->pos += 2U;
    while (lex->pos + 1U < lex->length &&
           !(lex->text[lex->pos] == '*' && lex->text[lex->pos + 1U] == '/')) {
        if (lex->text[lex->pos] == '\n') {
            lex->line++;
            lex->at_line_start = true;
        }
        lex->pos++;
    }
    if (lex->pos + 1U >= lex->length) {
        lex->error = "unterminated comment";
        lex->pos = lex->length;
        return true;
    }
    lex->pos += 2U;
    return true;
}
static bool skip_space(src_lex_t *lex)
{
    if (lex->pos >= lex->length) {
        return false;
    }
    char chr = lex->text[lex->pos];
    if (space_char(chr)) {
        lex->pos++;
        if (chr == '\n') {
            lex->line++;
            lex->at_line_start = true;
        }
        return true;
    }
    if (skip_line_comment(lex)) {
        return true;
    }
    return skip_block_comment(lex);
}
static size_t skip_marker_space(const src_lex_t *lex, size_t pos)
{
    while (pos < lex->length && (lex->text[pos] == ' ' || lex->text[pos] == '\t')) {
        pos++;
    }
    return pos;
}
static bool marker_starts(const src_lex_t *lex)
{
    size_t pos = skip_marker_space(lex, lex->pos + 1U);
    if (pos >= lex->length) {
        return false;
    }
    return lex->text[pos] >= '0' && lex->text[pos] <= '9';
}
static uint32_t read_marker_number(const src_lex_t *lex, size_t *pos)
{
    uint32_t number = 0U;
    while (*pos < lex->length && lex->text[*pos] >= '0' && lex->text[*pos] <= '9') {
        number = number * 10U + (uint32_t)(lex->text[*pos] - '0');
        (*pos)++;
    }
    return number;
}
static size_t read_marker_path(const src_lex_t *lex, size_t pos)
{
    size_t written = 0U;
    pos++;
    while (pos < lex->length && lex->text[pos] != '"') {
        char chr = lex->text[pos];
        if (chr == '\\' && pos + 1U < lex->length) {
            chr = lex->text[pos + 1U];
            pos++;
        }
        pos++;
        if (written + 1U < sizeof g_marker_path) {
            g_marker_path[written++] = chr;
        }
    }
    g_marker_path[written] = '\0';
    if (pos < lex->length && lex->text[pos] == '"') {
        pos++;
    }
    return pos;
}
static marker_flags_t read_marker_flags(const src_lex_t *lex, size_t *pos)
{
    marker_flags_t flags = {false, false, false};
    while (*pos < lex->length && lex->text[*pos] != '\n') {
        char chr = lex->text[*pos];
        if (chr == '1') {
            flags.enter = true;
        } else if (chr == '2') {
            flags.leave = true;
        } else if (chr == '3') {
            flags.system = true;
        }
        (*pos)++;
    }
    return flags;
}
/* Each file decides for itself: a product file that a system header includes is no system text. */
static bool apply_marker_span(src_lex_t *lex, marker_flags_t flags)
{
    if (flags.enter) {
        if (lex->depth >= 64U) {
            lex->error = "include nesting too deep";
            return false;
        }
        lex->depth++;
        lex->levels = lex->levels << 1U | (flags.system && system_path_known(g_marker_path) ? 1U : 0U);
    } else if (flags.leave && lex->depth > 0U) {
        lex->depth--;
        lex->levels >>= 1U;
    }
    lex->in_sys = flags.system && (lex->levels & 1U) != 0U;
    return true;
}
static bool apply_marker_path(src_lex_t *lex)
{
    uint32_t file_id = add_file_name(g_marker_path);
    if (file_id == UINT32_MAX) {
        lex->error = "too many line marker files";
        return false;
    }
    lex->file_id = file_id;
    return true;
}
static bool parse_line_marker(src_lex_t *lex)
{
    size_t pos = skip_marker_space(lex, lex->pos + 1U);
    uint32_t number = read_marker_number(lex, &pos);
    pos = skip_marker_space(lex, pos);
    bool has_path = pos < lex->length && lex->text[pos] == '"';
    if (has_path) {
        size_t begin = pos;
        pos = read_marker_path(lex, pos);
        lex->error = memchr(lex->text + begin, '\\', pos - begin) != NULL ? "a line marker has a file name with an escape" : lex->error;
    }
    marker_flags_t flags = read_marker_flags(lex, &pos);
    if (pos < lex->length) {
        pos++;
    }
    lex->pos = pos;
    lex->line = number;
    lex->at_line_start = true;
    return lex->error == NULL && (!has_path || (apply_marker_path(lex) && apply_marker_span(lex, flags)));
}
static void make_token(src_lex_t *lex, src_tok_t *tok, src_tok_kind_t kind, size_t start)
{
    tok->kind = kind;
    tok->off = start;
    tok->len = lex->pos - start;
    tok->line = lex->line;
    tok->file_id = lex->file_id;
    lex->at_line_start = false;
}
static bool lex_directive(src_lex_t *lex, src_tok_t *tok)
{
    size_t start = lex->pos;
    while (lex->pos < lex->length && lex->text[lex->pos] != '\n') {
        if (lex->text[lex->pos] == '\\' && lex->pos + 1U < lex->length &&
            lex->text[lex->pos + 1U] == '\n') {
            lex->pos += 2U;
            lex->line++;
        } else {
            lex->pos++;
        }
    }
    make_token(lex, tok, SRC_TOK_DIRECTIVE, start);
    if (lex->pos < lex->length) {
        lex->pos++;
        lex->line++;
        lex->at_line_start = true;
    }
    return true;
}
static bool lex_literal(src_lex_t *lex, src_tok_t *tok, size_t skip)
{
    size_t start = lex->pos;
    char quote = lex->text[lex->pos + skip];
    lex->pos += skip;
    lex->pos = skip_quoted(lex, lex->pos, quote);
    if (lex->error != NULL) {
        return false;
    }
    make_token(lex, tok, quote == '"' ? SRC_TOK_STRING : SRC_TOK_CHAR, start);
    return true;
}
static bool lex_ident(src_lex_t *lex, src_tok_t *tok)
{
    size_t start = lex->pos;
    while (lex->pos < lex->length && ident_char(lex->text[lex->pos])) {
        lex->pos++;
    }
    make_token(lex, tok, SRC_TOK_IDENT, start);
    return true;
}
static bool lex_number(src_lex_t *lex, src_tok_t *tok)
{
    size_t start = lex->pos;
    while (lex->pos < lex->length) {
        char chr = lex->text[lex->pos];
        if (ident_char(chr) || chr == '.') {
            lex->pos++;
            continue;
        }
        if ((chr == '+' || chr == '-') && lex->pos > start && exp_char(lex->text[lex->pos - 1U])) {
            lex->pos++;
            continue;
        }
        break;
    }
    make_token(lex, tok, SRC_TOK_NUMBER, start);
    return true;
}
static bool lex_token_at(src_lex_t *lex, src_tok_t *tok)
{
    char chr = lex->text[lex->pos];
    if (lex->at_line_start && chr == '#') {
        return lex_directive(lex, tok);
    }
    size_t prefix = string_prefix_length(lex->text, lex->length, lex->pos);
    if (prefix > 0U) {
        return lex_literal(lex, tok, prefix);
    }
    if (quote_char(chr)) {
        return lex_literal(lex, tok, 0U);
    }
    if (ident_start(chr)) {
        return lex_ident(lex, tok);
    }
    if (chr >= '0' && chr <= '9') {
        return lex_number(lex, tok);
    }
    size_t start = lex->pos++;
    make_token(lex, tok, SRC_TOK_PUNCT, start);
    return true;
}
static bool lex_prepare(src_lex_t *lex, bool *ready)
{
    for (;;) {
        if (lex->error != NULL) {
            return false;
        }
        if (lex->pos >= lex->length) {
            *ready = false;
            return true;
        }
        if (lex->at_line_start && lex->text[lex->pos] == '#' && marker_starts(lex)) {
            if (!parse_line_marker(lex)) {
                return false;
            }
            continue;
        }
        if (skip_space(lex)) {
            continue;
        }
        *ready = lex->pos < lex->length;
        return true;
    }
}
bool src_lex_next(src_lex_t *lex, src_tok_t *tok)
{
    for (;;) {
        bool ready = false;
        if (!lex_prepare(lex, &ready)) {
            return false;
        }
        if (!ready) {
            tok->kind = SRC_TOK_EOF;
            tok->off = lex->length;
            tok->len = 0U;
            tok->line = lex->line;
            tok->file_id = lex->file_id;
            return true;
        }
        if (!lex_token_at(lex, tok)) {
            return false;
        }
        if (!lex->in_sys || lex->headers) {
            return true;
        }
    }
}
