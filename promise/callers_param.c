#include "callers.h"

#include "source_lex.h"

#include <stdio.h>
#include <string.h>

static char g_param_raw[CALLERS_DECL_TEXT];
static char g_param_name[64];
static const char *const g_type_words[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "_Bool",
    "_Complex", "_Imaginary", "const", "volatile", "restrict", "struct", "union", "enum", "_Atomic"
};

typedef struct {
    int last_plain;
    int tag_plain;
    int star_index;
    int bracket_index;
    bool aggregate;
} name_scan_t;

static bool token_word(const char *text, callers_tok_t token, const char *word)
{
    size_t length = strlen(word);
    return token.len == length && memcmp(text + token.off, word, length) == 0;
}

static bool is_type_word(const char *text, callers_tok_t token)
{
    for (size_t index = 0U; index < sizeof g_type_words / sizeof g_type_words[0]; index++) {
        if (token_word(text, token, g_type_words[index])) {
            return true;
        }
    }
    return false;
}

static bool is_plain_identifier(const char *text, callers_tok_t token)
{
    return token.kind == (uint8_t)SRC_TOK_IDENT && !is_type_word(text, token);
}

static bool token_is(const char *text, callers_tok_t token, const char *word)
{
    return token.kind == (uint8_t)SRC_TOK_IDENT && token_word(text, token, word);
}

static bool join_tokens(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                        int skip_index, char *out, size_t cap)
{
    size_t used = 0U;
    out[0] = '\0';
    for (uint32_t index = start; index < end; index++) {
        if ((int)index == skip_index) {
            continue;
        }
        size_t length = tokens[index].len;
        if (used + length + (used > 0U ? 1U : 0U) + 1U > cap) {
            return false;
        }
        if (used > 0U) {
            out[used++] = ' ';
        }
        memcpy(out + used, text + tokens[index].off, length);
        used += length;
    }
    out[used] = '\0';
    return true;
}

static bool token_is_tag_word(const char *text, callers_tok_t token)
{
    return token_is(text, token, "struct") || token_is(text, token, "union") || token_is(text, token, "enum");
}

static void note_plain(const char *text, const callers_tok_t *tokens, uint32_t index, uint32_t start,
                       name_scan_t *scan)
{
    if (scan->tag_plain < 0 && index > start && token_is_tag_word(text, tokens[index - 1U])) {
        scan->tag_plain = (int)index;
    }
    scan->last_plain = (int)index;
}

static void scan_name_tokens(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                             name_scan_t *scan)
{
    memset(scan, 0, sizeof *scan);
    scan->last_plain = -1;
    scan->tag_plain = -1;
    scan->star_index = -1;
    scan->bracket_index = -1;
    for (uint32_t index = start; index < end; index++) {
        callers_tok_t token = tokens[index];
        if (token_is_tag_word(text, token)) {
            scan->aggregate = token_is(text, token, "struct") || token_is(text, token, "union");
            scan->tag_plain = -1;
        } else if (token_word(text, token, "*")) {
            scan->star_index = (int)index;
        } else if (token_word(text, token, "[")) {
            scan->bracket_index = (int)index;
        } else if (is_plain_identifier(text, token)) {
            note_plain(text, tokens, index, start, scan);
        }
    }
}

static int pointer_name_index(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                              const name_scan_t *scan)
{
    int after_star = -1;
    int plain_count = 0;
    for (uint32_t index = start; index < end; index++) {
        if ((int)index > scan->star_index && is_plain_identifier(text, tokens[index])) {
            after_star = (int)index;
        }
        if ((int)index < scan->star_index && is_plain_identifier(text, tokens[index])) {
            plain_count++;
        }
    }
    if (after_star >= 0 && (plain_count > 0 || scan->last_plain > scan->star_index)) {
        return after_star;
    }
    return -1;
}

static int array_name_index(const char *text, const callers_tok_t *tokens, uint32_t start,
                            const name_scan_t *scan)
{
    int before = -1;
    for (uint32_t index = start; index < (uint32_t)scan->bracket_index; index++) {
        if (is_plain_identifier(text, tokens[index])) {
            before = (int)index;
        }
    }
    return before;
}

static bool has_earlier_name_word(const char *text, const callers_tok_t *tokens, uint32_t start, int last)
{
    bool earlier_plain = false;
    bool earlier_type = false;
    for (uint32_t index = start; index < (uint32_t)last; index++) {
        earlier_plain = earlier_plain || is_plain_identifier(text, tokens[index]);
        earlier_type = earlier_type || is_type_word(text, tokens[index]);
    }
    return earlier_plain || earlier_type;
}

static int find_name_index(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                           bool pointer, bool array, bool *bad_aggregate)
{
    name_scan_t scan;
    scan_name_tokens(text, tokens, start, end, &scan);
    *bad_aggregate = scan.aggregate;
    if (scan.last_plain < 0 || scan.tag_plain == scan.last_plain) {
        return -1;
    }
    if (pointer) {
        return pointer_name_index(text, tokens, start, end, &scan);
    }
    if (array) {
        return array_name_index(text, tokens, start, &scan);
    }
    if (scan.last_plain > (int)start && has_earlier_name_word(text, tokens, start, scan.last_plain)) {
        return scan.last_plain;
    }
    return -1;
}

static void param_flags(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                        callers_param_t *param, bool *has_paren)
{
    bool pointer = false;
    bool array = false;
    bool aggregate = false;
    bool variadic = false;
    for (uint32_t index = start; index < end; index++) {
        pointer = pointer || token_word(text, tokens[index], "*");
        array = array || token_word(text, tokens[index], "[");
        *has_paren = *has_paren || token_word(text, tokens[index], "(");
        variadic = variadic || token_word(text, tokens[index], ".");
    }
    find_name_index(text, tokens, start, end, pointer, array, &aggregate);
    param->bad = pointer || array || aggregate || *has_paren || variadic;
}

static bool place_plain_type(const char *raw, bool placed, callers_param_t *param)
{
    size_t used = 0U;
    for (size_t index = 0U; raw[index] != '\0'; index++) {
        bool bracket = raw[index] == '[' && !placed;
        if (bracket) {
            int wrote = snprintf(param->type_decl + used, sizeof param->type_decl - used, " %s ", g_param_name);
            if (wrote < 0 || (size_t)wrote >= sizeof param->type_decl - used) {
                return false;
            }
            used += (size_t)wrote;
            placed = true;
        }
        if (used + 1U >= sizeof param->type_decl) {
            return false;
        }
        param->type_decl[used++] = raw[index];
    }
    if (!placed) {
        int wrote = snprintf(param->type_decl + used, sizeof param->type_decl - used, " %s", g_param_name);
        if (wrote < 0 || (size_t)wrote >= sizeof param->type_decl - used) {
            return false;
        }
        used += (size_t)wrote;
    }
    param->type_decl[used] = '\0';
    return true;
}

static bool build_param(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                        callers_param_t *param, uint32_t number)
{
    bool has_paren = false;
    bool dummy_aggregate = false;
    param_flags(text, tokens, start, end, param, &has_paren);
    (void)snprintf(param->var_name, sizeof param->var_name, "_cg_p%u", number);
    (void)snprintf(g_param_name, sizeof g_param_name, "%s", param->var_name);
    if (has_paren) {
        bool ok = join_tokens(text, tokens, start, end, -1, param->type_decl, sizeof param->type_decl);
        (void)snprintf(param->type_cast, sizeof param->type_cast, "int");
        return ok;
    }
    bool pointer = false;
    bool array = false;
    for (uint32_t index = start; index < end; index++) {
        pointer = pointer || token_word(text, tokens[index], "*");
        array = array || token_word(text, tokens[index], "[");
    }
    int name_index = find_name_index(text, tokens, start, end, pointer, array, &dummy_aggregate);
    if (!join_tokens(text, tokens, start, end, name_index, g_param_raw, sizeof g_param_raw) ||
        !place_plain_type(g_param_raw, false, param)) {
        return false;
    }
    return join_tokens(text, tokens, start, end, name_index, param->type_cast, sizeof param->type_cast);
}

static bool append_param(callers_proto_t *proto, const char *text, const callers_tok_t *tokens,
                         uint32_t start, uint32_t end)
{
    if (proto->param_count >= CALLERS_MAX_PARAMS) {
        return false;
    }
    if (start >= end) {
        return true;
    }
    callers_param_t *param = &proto->params[proto->param_count];
    if (!build_param(text, tokens, start, end, param, proto->param_count)) {
        return false;
    }
    proto->bad_params = proto->bad_params || param->bad;
    proto->param_count++;
    return true;
}

bool callers_parse_param_list(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                              callers_proto_t *proto)
{
    proto->param_count = 0U;
    proto->bad_params = false;
    if (start >= end) {
        return true;
    }
    if (end == start + 1U && token_is(text, tokens[start], "void")) {
        return true;
    }
    uint32_t segment = start;
    uint32_t depth = 0U;
    for (uint32_t index = start; index <= end; index++) {
        bool split = index == end || (depth == 0U && token_word(text, tokens[index], ","));
        if (split) {
            if (!append_param(proto, text, tokens, segment, index)) {
                return false;
            }
            segment = index + 1U;
            continue;
        }
        depth += (token_word(text, tokens[index], "(") || token_word(text, tokens[index], "[")) ? 1U : 0U;
        if ((token_word(text, tokens[index], ")") || token_word(text, tokens[index], "]")) && depth > 0U) {
            depth--;
        }
    }
    return true;
}
