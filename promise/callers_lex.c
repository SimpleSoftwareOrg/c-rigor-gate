#include "callers.h"

#include "source_lex.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    callers_proto_t proto;
    char name[PROMISE_NAME_MAX];
    bool is_static;
    bool parsed;
    size_t name_offset;
    size_t name_length;
    uint32_t name_line;
    uint32_t name_file;
} lex_header_t;

static callers_outside_t g_found_outside;
static callers_tok_t g_header_tokens[CALLERS_HEADER_TOKENS];
static uint32_t g_found_header_count;
static callers_tok_t g_clean_tokens[CALLERS_HEADER_TOKENS];
static lex_header_t g_header_info;
static char g_lex_error[PROMISE_REASON_MAX];
static const char *const g_storage_words[] = {
    "extern", "static", "inline", "__inline", "__inline__", "_Noreturn", "auto", "register"
};
static const char *const g_type_words[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "_Bool",
    "_Complex", "_Imaginary", "const", "volatile", "restrict", "struct", "union", "enum", "_Atomic"
};

static bool token_word(const char *text, callers_tok_t token, const char *word)
{
    size_t length = strlen(word);
    return token.len == length && memcmp(text + token.off, word, length) == 0;
}

static bool token_word_list(const char *text, callers_tok_t token, const char *const *words, size_t count)
{
    for (size_t index = 0U; index < count; index++) {
        if (token_word(text, token, words[index])) {
            return true;
        }
    }
    return false;
}

static bool is_storage_word(const char *text, callers_tok_t token)
{
    return token_word_list(text, token, g_storage_words, sizeof g_storage_words / sizeof g_storage_words[0]);
}

static bool is_type_word(const char *text, callers_tok_t token)
{
    return token_word_list(text, token, g_type_words, sizeof g_type_words / sizeof g_type_words[0]);
}

static bool next_callers_token(src_lex_t *lex, callers_tok_t *token)
{
    for (;;) {
        src_tok_t source;
        if (!src_lex_next(lex, &source)) {
            return false;
        }
        if (source.kind == SRC_TOK_EOF) {
            return false;
        }
        if (source.kind == SRC_TOK_DIRECTIVE) {
            continue;
        }
        token->off = source.off;
        token->len = source.len;
        token->line = source.line;
        token->file_id = source.file_id;
        token->kind = (uint8_t)source.kind;
        return true;
    }
}

static bool append_header_token(uint32_t *count, callers_tok_t token, const char **error)
{
    if (*count >= CALLERS_HEADER_TOKENS) {
        *error = "function declaration is too long";
        return false;
    }
    g_header_tokens[(*count)++] = token;
    return true;
}

static bool attribute_starts(const char *text, callers_tok_t token);
static bool is_keyword_word(const char *text, callers_tok_t token);

static uint32_t prev_ignoring_attrs(const char *text, const callers_tok_t *tokens, int64_t index)
{
    while (index >= 0) {
        if (token_word(text, tokens[index], ")")) {
            uint32_t depth = 0U;
            int64_t at = index;
            while (at >= 0) {
                if (token_word(text, tokens[at], ")")) {
                    depth++;
                } else if (token_word(text, tokens[at], "(")) {
                    depth--;
                    if (depth == 0U) {
                        break;
                    }
                }
                at--;
            }
            if (at > 0 && attribute_starts(text, tokens[at - 1])) {
                index = at - 2;
                continue;
            }
        }
        if (token_word(text, tokens[index], "]")) {
            uint32_t depth = 0U;
            int64_t at = index;
            while (at >= 0) {
                if (token_word(text, tokens[at], "]")) {
                    depth++;
                } else if (token_word(text, tokens[at], "[")) {
                    depth--;
                    if (depth == 0U) {
                        break;
                    }
                }
                at--;
            }
            if (at >= 0 && at + 1 < index && token_word(text, tokens[at + 1], "[")) {
                index = at - 1;
                continue;
            }
        }
        return (uint32_t)index;
    }
    return UINT32_MAX;
}

static bool header_brace_is_aggregate(const char *text, const callers_tok_t *tokens, uint32_t count)
{
    if (count == 0U) {
        return false;
    }
    uint32_t last = prev_ignoring_attrs(text, tokens, (int64_t)count - 1);
    if (last == UINT32_MAX) {
        return false;
    }
    if (token_word(text, tokens[last], "struct") || token_word(text, tokens[last], "union") ||
        token_word(text, tokens[last], "enum")) {
        return true;
    }
    if (tokens[last].kind != (uint8_t)SRC_TOK_IDENT || is_keyword_word(text, tokens[last])) {
        return false;
    }
    if (last == 0U) {
        return false;
    }
    uint32_t prev = prev_ignoring_attrs(text, tokens, (int64_t)last - 1);
    if (prev == UINT32_MAX) {
        return false;
    }
    return token_word(text, tokens[prev], "struct") || token_word(text, tokens[prev], "union") ||
           token_word(text, tokens[prev], "enum");
}

static bool append_aggregate_header(src_lex_t *lex, const char *text, uint32_t *header_count, const char **error)
{
    uint32_t depth = 1U;
    callers_tok_t inner;
    while (depth > 0U) {
        if (!next_callers_token(lex, &inner)) {
            *error = "unterminated type definition";
            return false;
        }
        if (token_word(text, inner, "{")) {
            depth++;
        } else if (token_word(text, inner, "}")) {
            depth--;
        }
        bool is_kept = *header_count < CALLERS_AGGREGATE_TOKENS;
        if (is_kept && !append_header_token(header_count, inner, error)) {
            return false;
        }
    }
    return true;
}

static bool skip_braced_body_span(src_lex_t *lex, size_t *out_end, const char **error)
{
    uint32_t depth = 1U;
    callers_tok_t token;
    while (depth > 0U) {
        if (!next_callers_token(lex, &token)) {
            *error = "unterminated function body";
            return false;
        }
        if (token_word(lex->text, token, "{")) {
            depth++;
        } else if (token_word(lex->text, token, "}")) {
            depth--;
        }
    }
    if (out_end != NULL) {
        *out_end = lex->pos;
    }
    return true;
}

static bool skip_braced_body(src_lex_t *lex, const char **error)
{
    return skip_braced_body_span(lex, NULL, error);
}

static bool capture_body(src_lex_t *lex, callers_tok_t *body, uint32_t *count, const char **error)
{
    uint32_t depth = 1U;
    callers_tok_t token;
    *count = 0U;
    while (depth > 0U) {
        if (!next_callers_token(lex, &token)) {
            *error = "unterminated function body";
            return false;
        }
        if (token_word(lex->text, token, "{")) {
            depth++;
        } else if (token_word(lex->text, token, "}")) {
            depth--;
            if (depth == 0U) {
                break;
            }
        }
        if (*count >= CALLERS_BODY_TOKENS) {
            *error = "function body is too long";
            return false;
        }
        body[(*count)++] = token;
    }
    return true;
}

static bool attribute_starts(const char *text, callers_tok_t token)
{
    return token_word(text, token, "__attribute__") || token_word(text, token, "__attribute");
}

static bool is_qualifier_word(const char *text, callers_tok_t token)
{
    return token_word(text, token, "const") || token_word(text, token, "volatile") ||
           token_word(text, token, "restrict") || token_word(text, token, "_Atomic");
}

static bool is_basic_type_word(const char *text, callers_tok_t token)
{
    static const char *const basic[] = {
        "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
        "_Bool", "_Complex", "_Imaginary"
    };
    return token_word_list(text, token, basic, sizeof basic / sizeof basic[0]);
}

static bool is_other_keyword(const char *text, callers_tok_t token)
{
    static const char *const words[] = {
        "if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue",
        "goto", "return", "sizeof", "typedef", "_Static_assert", "_Alignas", "_Alignof",
        "_Generic", "_Pragma", "__asm", "__asm__", "asm", "typeof", "__typeof", "__typeof__",
        "__func__", "__extension__"
    };
    return token_word_list(text, token, words, sizeof words / sizeof words[0]);
}

static bool is_keyword_word(const char *text, callers_tok_t token)
{
    return is_storage_word(text, token) || is_type_word(text, token) || is_other_keyword(text, token);
}

static void skip_attribute_tokens(const char *text, const callers_tok_t *input, uint32_t count, uint32_t *index)
{
    uint32_t depth = 0U;
    uint32_t pos = *index + 1U;
    while (pos < count) {
        if (token_word(text, input[pos], "(")) {
            depth++;
        } else if (token_word(text, input[pos], ")")) {
            if (depth > 0U) {
                depth--;
            }
            if (depth == 0U) {
                pos++;
                break;
            }
        }
        pos++;
    }
    *index = pos;
}

static void skip_bracket_attribute(const char *text, const callers_tok_t *input, uint32_t count, uint32_t *index)
{
    uint32_t depth = 0U;
    uint32_t pos = *index;
    while (pos < count) {
        if (token_word(text, input[pos], "[")) {
            depth++;
        } else if (token_word(text, input[pos], "]")) {
            if (depth > 0U) {
                depth--;
            }
            if (depth == 0U) {
                pos++;
                break;
            }
        }
        pos++;
    }
    *index = pos;
}

static bool copy_without_attributes(const char *text, const callers_tok_t *input, uint32_t count,
                                    callers_tok_t *output, uint32_t *out_count)
{
    uint32_t index = 0U;
    *out_count = 0U;
    while (index < count) {
        if (attribute_starts(text, input[index])) {
            skip_attribute_tokens(text, input, count, &index);
            continue;
        }
        if (token_word(text, input[index], "[") && index + 1U < count &&
            token_word(text, input[index + 1U], "[")) {
            skip_bracket_attribute(text, input, count, &index);
            continue;
        }
        if (token_word(text, input[index], "__extension__")) {
            index++;
            continue;
        }
        output[(*out_count)++] = input[index++];
    }
    return true;
}

static bool skip_balanced_braces(const char *text, const callers_tok_t *tokens, uint32_t count, uint32_t *pos)
{
    uint32_t depth = 0U;
    uint32_t at = *pos;
    while (at < count) {
        if (token_word(text, tokens[at], "{")) {
            depth++;
        } else if (token_word(text, tokens[at], "}")) {
            if (depth > 0U) {
                depth--;
            }
            if (depth == 0U) {
                at++;
                *pos = at;
                return true;
            }
        }
        at++;
    }
    return false;
}

static bool skip_brackets(const char *text, const callers_tok_t *tokens, uint32_t count, uint32_t *pos)
{
    uint32_t depth = 0U;
    uint32_t at = *pos;
    while (at < count) {
        if (token_word(text, tokens[at], "[")) {
            depth++;
        } else if (token_word(text, tokens[at], "]")) {
            if (depth > 0U) {
                depth--;
            }
            if (depth == 0U) {
                at++;
                *pos = at;
                return true;
            }
        }
        at++;
    }
    return false;
}

static bool find_close_paren(const char *text, const callers_tok_t *tokens, uint32_t open_index, uint32_t count,
                             uint32_t *close_index)
{
    uint32_t depth = 0U;
    for (uint32_t index = open_index; index < count; index++) {
        if (token_word(text, tokens[index], "(")) {
            depth++;
        } else if (token_word(text, tokens[index], ")")) {
            depth--;
            if (depth == 0U) {
                *close_index = index;
                return true;
            }
        }
    }
    return false;
}

static bool parse_specifiers(const char *text, const callers_tok_t *tokens, uint32_t end)
{
    uint32_t pos = 0U;
    bool saw_type = false;
    while (pos < end) {
        if (is_storage_word(text, tokens[pos]) || is_qualifier_word(text, tokens[pos])) {
            pos++;
            continue;
        }
        if (token_word(text, tokens[pos], "struct") || token_word(text, tokens[pos], "union") ||
            token_word(text, tokens[pos], "enum")) {
            pos++;
            bool has_tag = false;
            bool has_body = false;
            if (pos < end && tokens[pos].kind == (uint8_t)SRC_TOK_IDENT &&
                !is_keyword_word(text, tokens[pos])) {
                has_tag = true;
                pos++;
            }
            if (pos < end && token_word(text, tokens[pos], "{")) {
                if (!skip_balanced_braces(text, tokens, end, &pos)) {
                    return false;
                }
                has_body = true;
            }
            if (!has_tag && !has_body) {
                return false;
            }
            saw_type = true;
            continue;
        }
        if (is_basic_type_word(text, tokens[pos])) {
            saw_type = true;
            pos++;
            continue;
        }
        if (tokens[pos].kind == (uint8_t)SRC_TOK_IDENT && !is_keyword_word(text, tokens[pos])) {
            saw_type = true;
            pos++;
            continue;
        }
        return false;
    }
    return saw_type;
}

typedef struct {
    bool has_name;
    uint32_t name_index;
    bool has_params;
    uint32_t open_index;
    uint32_t close_index;
    bool complex_return;
    bool root_pointer;
    bool own_pointer;
    uint32_t ptr_start;
    uint32_t ptr_end;
} decl_parse_t;

static bool parse_declarator(const char *text, const callers_tok_t *tokens, uint32_t *pos, uint32_t end,
                             decl_parse_t *out)
{
    memset(out, 0, sizeof *out);
    uint32_t start = *pos;
    uint32_t ptr_end = start;
    while (*pos < end && token_word(text, tokens[*pos], "*")) {
        out->own_pointer = true;
        (*pos)++;
        while (*pos < end && is_qualifier_word(text, tokens[*pos])) {
            (*pos)++;
        }
        ptr_end = *pos;
    }
    out->ptr_start = start;
    out->ptr_end = ptr_end;
    bool grouped = false;
    bool group_root_pointer = false;
    if (*pos < end && token_word(text, tokens[*pos], "(")) {
        grouped = true;
        (*pos)++;
        decl_parse_t inner;
        if (!parse_declarator(text, tokens, pos, end, &inner) || *pos >= end ||
            !token_word(text, tokens[*pos], ")")) {
            return false;
        }
        (*pos)++;
        group_root_pointer = inner.root_pointer;
        bool own_pointer = out->own_pointer;
        uint32_t own_start = out->ptr_start;
        uint32_t own_end = out->ptr_end;
        *out = inner;
        out->own_pointer = own_pointer;
        out->ptr_start = own_start;
        out->ptr_end = own_end;
        out->root_pointer = own_pointer || group_root_pointer;
    } else if (*pos < end && tokens[*pos].kind == (uint8_t)SRC_TOK_IDENT &&
               !is_keyword_word(text, tokens[*pos])) {
        out->has_name = true;
        out->name_index = *pos;
        out->root_pointer = out->own_pointer;
        (*pos)++;
    } else {
        return false;
    }
    while (*pos < end) {
        if (token_word(text, tokens[*pos], "(")) {
            uint32_t open = *pos;
            uint32_t close = 0U;
            if (!find_close_paren(text, tokens, open, end, &close)) {
                return false;
            }
            if (!out->has_params && !(grouped && group_root_pointer)) {
                out->has_params = true;
                out->open_index = open;
                out->close_index = close;
            } else {
                out->complex_return = true;
            }
            *pos = close + 1U;
            continue;
        }
        if (token_word(text, tokens[*pos], "[")) {
            if (!skip_brackets(text, tokens, end, pos)) {
                return false;
            }
            if (out->has_params) {
                out->complex_return = true;
            }
            continue;
        }
        break;
    }
    return true;
}

static void fill_header_name(const char *text, const callers_tok_t *tokens, uint32_t name_index,
                             lex_header_t *header)
{
    size_t name_length = tokens[name_index].len < sizeof header->name - 1U
                             ? tokens[name_index].len : sizeof header->name - 1U;
    memcpy(header->name, text + tokens[name_index].off, name_length);
    header->name[name_length] = '\0';
    header->name_offset = tokens[name_index].off;
    header->name_length = tokens[name_index].len;
    header->name_line = tokens[name_index].line;
    header->name_file = tokens[name_index].file_id;
    for (uint32_t index = 0U; index < name_index; index++) {
        if (token_word(text, tokens[index], "static")) {
            header->is_static = true;
        }
    }
}

static bool append_type_token(const char *text, callers_tok_t token, char *out, size_t cap, size_t *used)
{
    if (*used + token.len + (*used > 0U ? 1U : 0U) + 1U > cap) {
        return false;
    }
    if (*used > 0U) {
        out[(*used)++] = ' ';
    }
    memcpy(out + *used, text + token.off, token.len);
    *used += token.len;
    out[*used] = '\0';
    return true;
}

static bool fill_header_type(const char *text, const callers_tok_t *tokens, uint32_t split,
                             const decl_parse_t *decl, lex_header_t *header)
{
    size_t used = 0U;
    uint32_t braces = 0U;
    uint32_t kept = 0U;
    bool only_void = false;
    header->proto.return_type[0] = '\0';
    for (uint32_t index = 0U; index < split; index++) {
        if (token_word(text, tokens[index], "{")) {
            braces++;
        }
        if (!(braces == 0U && is_storage_word(text, tokens[index]))) {
            if (!append_type_token(text, tokens[index], header->proto.return_type,
                                   sizeof header->proto.return_type, &used)) {
                return false;
            }
            kept++;
            only_void = token_word(text, tokens[index], "void");
        }
        if (token_word(text, tokens[index], "}") && braces > 0U) {
            braces--;
        }
    }
    if (decl->own_pointer) {
        for (uint32_t index = decl->ptr_start; index < decl->ptr_end; index++) {
            if (!append_type_token(text, tokens[index], header->proto.return_type,
                                   sizeof header->proto.return_type, &used)) {
                return false;
            }
            kept++;
            only_void = false;
        }
    }
    if (used == 0U) {
        return false;
    }
    header->proto.valid = true;
    header->proto.returns_void = kept == 1U && only_void;
    header->proto.return_known = !decl->complex_return;
    return true;
}

static bool parse_header(const char *text, const callers_tok_t *raw, uint32_t raw_count, lex_header_t *header)
{
    uint32_t count = 0U;
    memset(header, 0, sizeof *header);
    if (!copy_without_attributes(text, raw, raw_count, g_clean_tokens, &count) || count < 3U) {
        return true;
    }
    bool found = false;
    decl_parse_t decl;
    uint32_t split = 0U;
    for (uint32_t candidate = 1U; candidate < count; candidate++) {
        if (!parse_specifiers(text, g_clean_tokens, candidate)) {
            continue;
        }
        uint32_t pos = candidate;
        decl_parse_t parsed;
        if (!parse_declarator(text, g_clean_tokens, &pos, count, &parsed) || pos != count ||
            !parsed.has_name || !parsed.has_params) {
            continue;
        }
        decl = parsed;
        split = candidate;
        found = true;
        break;
    }
    if (!found) {
        return true;
    }
    uint32_t name_index = decl.name_index;
    fill_header_name(text, g_clean_tokens, name_index, header);
    if (!fill_header_type(text, g_clean_tokens, split, &decl, header)) {
        return true;
    }
    if (!callers_parse_param_list(text, g_clean_tokens, decl.open_index + 1U, decl.close_index, &header->proto)) {
        return true;
    }
    header->parsed = true;
    return true;
}

static bool collect_def(const lex_header_t *info, uint32_t source_index, const char **error)
{
    callers_context_t *context = callers_context();
    if (context->def_count >= CALLERS_MAX_DEFS) {
        *error = "too many function definitions";
        return false;
    }
    callers_def_t *def = &context->defs[context->def_count++];
    (void)snprintf(def->name, sizeof def->name, "%s", info->name);
    const char *file = src_lex_file(info->name_file);
    (void)snprintf(def->file, sizeof def->file, "%s", file != NULL ? file : "");
    def->line = info->name_line;
    def->is_static = info->is_static;
    def->offset = info->name_offset;
    def->token_length = info->name_length;
    def->source_index = source_index;
    def->construct = false;
    def->body_start = 0U;
    def->body_end = 0U;
    return true;
}

static bool parse_prototype_header(const char *text, uint32_t header_count, const char *function_name,
                                   callers_proto_t *proto, bool *found, const char **error)
{
    if (!parse_header(text, g_header_tokens, header_count, &g_header_info)) {
        *error = g_lex_error;
        return false;
    }
    if (g_header_info.parsed && strcmp(g_header_info.name, function_name) == 0 && g_header_info.proto.valid &&
        g_header_info.proto.return_known) {
        *proto = g_header_info.proto;
        *found = true;
    }
    return true;
}

bool callers_lex_prototype(const char *text, size_t length, const char *shown_path, const char *function_name,
                           callers_proto_t *proto, bool *found, const char **error)
{
    src_lex_t lex;
    callers_tok_t token;
    uint32_t header_count = 0U;
    *found = false;
    src_lex_init(&lex, text, length, shown_path);
    while (next_callers_token(&lex, &token)) {
        if (token_word(text, token, "{")) {
            if (header_brace_is_aggregate(text, g_header_tokens, header_count)) {
                if (!append_header_token(&header_count, token, error) ||
                    !append_aggregate_header(&lex, text, &header_count, error)) {
                    return false;
                }
                continue;
            }
            if (!parse_prototype_header(text, header_count, function_name, proto, found, error) ||
                !skip_braced_body(&lex, error)) {
                return false;
            }
            header_count = 0U;
            continue;
        }
        if (token_word(text, token, ";")) {
            if (!parse_prototype_header(text, header_count, function_name, proto, found, error)) {
                return false;
            }
            header_count = 0U;
            continue;
        }
        if (token_word(text, token, "}")) {
            header_count = 0U;
            continue;
        }
        if (!append_header_token(&header_count, token, error)) {
            return false;
        }
    }
    return true;
}

static bool capture_matching_function(src_lex_t *lex, callers_proto_t *proto, bool *found, uint32_t *body_count,
                                      const char **error)
{
    callers_context_t *context = callers_context();
    *found = true;
    if (proto != NULL) {
        *proto = g_header_info.proto;
    }
    if (!capture_body(lex, context->body, &context->body_count, error)) {
        return false;
    }
    *body_count = context->body_count;
    return true;
}

bool callers_lex_function(const char *text, size_t length, const char *shown_path, const char *function_name,
                          callers_proto_t *proto, bool *found, uint32_t *body_start, uint32_t *body_count,
                          const char **error)
{
    src_lex_t lex;
    callers_tok_t token;
    uint32_t header_count = 0U;
    *found = false;
    *body_start = 0U;
    *body_count = 0U;
    src_lex_init(&lex, text, length, shown_path);
    while (next_callers_token(&lex, &token)) {
        if (token_word(text, token, "{")) {
            if (header_brace_is_aggregate(text, g_header_tokens, header_count)) {
                if (!append_header_token(&header_count, token, error) ||
                    !append_aggregate_header(&lex, text, &header_count, error)) {
                    return false;
                }
                continue;
            }
            if (!parse_header(text, g_header_tokens, header_count, &g_header_info)) {
                *error = g_lex_error;
                return false;
            }
            g_found_header_count = header_count;
            header_count = 0U;
            if (g_header_info.parsed && strcmp(g_header_info.name, function_name) == 0) {
                return capture_matching_function(&lex, proto, found, body_count, error);
            }
            if (!skip_braced_body(&lex, error)) {
                return false;
            }
            continue;
        }
        if (token_word(text, token, ";") || token_word(text, token, "}")) {
            header_count = 0U;
            continue;
        }
        if (!append_header_token(&header_count, token, error)) {
            return false;
        }
    }
    return true;
}

const callers_tok_t *callers_lex_found_header(uint32_t *count)
{
    *count = g_found_header_count;
    return g_header_tokens;
}

/* The first word of a definition; its name when a type of its own stands before it. */
static size_t header_begins(const char *text, uint32_t header_count)
{
    for (uint32_t index = 0U; index < header_count; index++) {
        if (token_word(text, g_header_tokens[index], "{")) {
            return g_header_info.name_offset;
        }
    }
    return header_count > 0U ? g_header_tokens[0].off : 0U;
}

bool callers_lex_scan_defs(const char *text, size_t length, const char *shown_path, uint32_t source_index,
                           const char **error)
{
    callers_context_t *context = callers_context();
    src_lex_t lex;
    callers_tok_t token;
    uint32_t header_count = 0U;
    src_lex_init(&lex, text, length, shown_path);
    while (next_callers_token(&lex, &token)) {
        if (token_word(text, token, "{")) {
            if (header_brace_is_aggregate(text, g_header_tokens, header_count)) {
                if (!append_header_token(&header_count, token, error) ||
                    !append_aggregate_header(&lex, text, &header_count, error)) {
                    return false;
                }
                continue;
            }
            if (!parse_header(text, g_header_tokens, header_count, &g_header_info)) {
                *error = g_lex_error;
                return false;
            }
            size_t header_start = header_begins(text, header_count);
            header_count = 0U;
            size_t body_end = token.off + token.len;
            if (!skip_braced_body_span(&lex, &body_end, error)) {
                return false;
            }
            if (g_header_info.parsed) {
                bool keep = collect_def(&g_header_info, source_index, error);
                if (!keep) {
                    return false;
                }
                callers_def_t *def = &context->defs[context->def_count - 1U];
                def->header_start = header_start;
                def->body_start = token.off;
                def->body_end = body_end;
            }
            continue;
        }
        if (token_word(text, token, ";") || token_word(text, token, "}")) {
            header_count = 0U;
            continue;
        }
        if (!append_header_token(&header_count, token, error)) {
            return false;
        }
    }
    return true;
}

static bool source_token_promise_named(const char *text, size_t off, size_t length)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        if (length == strlen(promise->name) && memcmp(text + off, promise->name, length) == 0) {
            return true;
        }
    }
    return false;
}

bool callers_lex_mentions_only_prototypes(const char *text, size_t length, const char *shown_path, bool *has_any,
                                          bool *only_prototypes, const char **error)
{
    *has_any = false;
    *only_prototypes = true;
    src_lex_t lex;
    src_lex_init(&lex, text, length, shown_path);
    uint32_t mentions = 0U;
    for (;;) {
        src_tok_t tok;
        if (!src_lex_next(&lex, &tok)) {
            *error = lex.error != NULL ? lex.error : "cannot scan source";
            return false;
        }
        if (tok.kind == SRC_TOK_EOF) {
            break;
        }
        if (tok.kind == SRC_TOK_IDENT && source_token_promise_named(text, tok.off, tok.len)) {
            mentions++;
        }
    }
    if (mentions == 0U) {
        return true;
    }
    uint32_t prototypes = 0U;
    callers_tok_t token;
    uint32_t header_count = 0U;
    src_lex_init(&lex, text, length, shown_path);
    while (next_callers_token(&lex, &token)) {
        if (token_word(text, token, "{")) {
            if (header_brace_is_aggregate(text, g_header_tokens, header_count)) {
                if (!append_header_token(&header_count, token, error) ||
                    !append_aggregate_header(&lex, text, &header_count, error)) {
                    return false;
                }
                continue;
            }
            if (!parse_header(text, g_header_tokens, header_count, &g_header_info)) {
                *error = g_lex_error;
                return false;
            }
            header_count = 0U;
            if (!skip_braced_body(&lex, error)) {
                return false;
            }
            continue;
        }
        if (token_word(text, token, ";")) {
            if (!parse_header(text, g_header_tokens, header_count, &g_header_info)) {
                *error = g_lex_error;
                return false;
            }
            if (g_header_info.parsed && g_header_info.proto.valid && g_header_info.proto.return_known) {
                callers_context_t *context = callers_context();
                for (uint32_t index = 0U; index < context->promise_count; index++) {
                    const callers_promise_t *promise = &context->promises[index];
                    if (strcmp(promise->name, g_header_info.name) == 0) {
                        prototypes++;
                        break;
                    }
                }
            }
            header_count = 0U;
            continue;
        }
        if (token_word(text, token, "}")) {
            header_count = 0U;
            continue;
        }
        if (!append_header_token(&header_count, token, error)) {
            return false;
        }
    }
    *has_any = true;
    *only_prototypes = prototypes == mentions;
    return true;
}

static int lex_promise_index(const char *text, callers_tok_t token)
{
    callers_context_t *context = callers_context();
    if (token.kind != (uint8_t)SRC_TOK_IDENT) {
        return -1;
    }
    for (uint32_t index = 0U; index < context->promise_count; index++) {
        const callers_promise_t *promise = &context->promises[index];
        if (token.len == strlen(promise->name) &&
            memcmp(text + token.off, promise->name, token.len) == 0) {
            return (int)index;
        }
    }
    return -1;
}

static bool lex_static_shadow(uint32_t source_index, const char *name)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        const callers_def_t *def = &context->defs[index];
        if (def->source_index == source_index && def->is_static && strcmp(def->name, name) == 0) {
            return true;
        }
    }
    return false;
}

bool callers_member_sign(const char *text, size_t offset)
{
    if (text[offset] == '.') {
        return offset == 0U || text[offset - 1U] != '.';
    }
    size_t lines = 0U;
    while (text[offset] == '>' && lines < offset && text[offset - 1U - lines] == '-') {
        lines++;
    }
    return lines % 2U == 1U;
}

/* The member of `__builtin_offsetof(type, member)`. */
static bool lex_offsetof_member(const char *text, const callers_tok_t *tokens, uint32_t index)
{
    static const char *const opens[] = {"(", "[", "{"};
    static const char *const closes[] = {")", "]", "}"};
    uint32_t at = index > 0U ? index - 1U : 0U;
    uint32_t depth = 0U;
    if (!token_word(text, tokens[at], ",")) {
        return false;
    }
    while (at > 0U && (depth > 0U || !token_word_list(text, tokens[at], opens, 3U))) {
        depth += token_word_list(text, tokens[at], closes, 3U) ? 1U : 0U;
        depth -= token_word_list(text, tokens[at], opens, 3U) ? 1U : 0U;
        at--;
    }
    return at > 0U && token_word(text, tokens[at], "(") && token_word(text, tokens[at - 1U], "__builtin_offsetof");
}

static bool lex_member_access(const char *text, const callers_tok_t *tokens, uint32_t index)
{
    return index > 0U && (callers_member_sign(text, tokens[index - 1U].off) || lex_offsetof_member(text, tokens, index));
}

static void count_program_call(callers_outside_t *use, const callers_outside_t *found)
{
    if (!found->in_program) {
        return;
    }
    bool is_same_instance = strcmp(use->program, found->program) == 0;
    use->instance_calls = is_same_instance ? use->instance_calls + 1U : 1U;
    (void)snprintf(use->program, sizeof use->program, "%s", found->program);
    if (use->instance_calls > use->program_calls) {
        use->program_calls = use->instance_calls;
    }
}

static bool same_outside_use(const callers_outside_t *use, const callers_outside_t *found)
{
    return use->line == found->line && strcmp(use->callee, found->callee) == 0 &&
           strcmp(use->file, found->file) == 0 && strcmp(use->caller, found->caller) == 0;
}

bool callers_add_outside_use(const callers_outside_t *found, const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->outside_count; index++) {
        callers_outside_t *use = &context->outside[index];
        if (same_outside_use(use, found)) {
            use->in_program = use->in_program || found->in_program;
            count_program_call(use, found);
            return true;
        }
    }
    if (context->outside_count >= CALLERS_MAX_OUTSIDE) {
        *error = "too many uses of promised functions outside functions";
        return false;
    }
    callers_outside_t *added = &context->outside[context->outside_count++];
    *added = *found;
    count_program_call(added, found);
    return true;
}

static bool annotate_outside_tokens(const char *text, const callers_tok_t *tokens, uint32_t count,
                                    uint32_t source_index, bool is_body, const char **error)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < count; index++) {
        int promise = lex_promise_index(text, tokens[index]);
        if (promise < 0 || lex_member_access(text, tokens, index)) {
            continue;
        }
        const char *name = context->promises[promise].name;
        if (lex_static_shadow(source_index, name)) {
            continue;
        }
        bool followed = index + 1U < count && token_word(text, tokens[index + 1U], "(");
        if (followed && !is_body) {
            continue;
        }
        const char *file = src_lex_file(tokens[index].file_id);
        memset(&g_found_outside, 0, sizeof g_found_outside);
        g_found_outside.line = tokens[index].line;
        (void)snprintf(g_found_outside.callee, sizeof g_found_outside.callee, "%s", name);
        (void)snprintf(g_found_outside.file, sizeof g_found_outside.file, "%s", file != NULL ? file : "");
        if (!callers_add_outside_use(&g_found_outside, error)) {
            return false;
        }
    }
    return true;
}

static void annotate_body_use(callers_def_t *def, const char *callee, const callers_tok_t *token)
{
    def->uses_text = true;
    if (def->trigger_callee[0] == '\0') {
        (void)snprintf(def->trigger_callee, sizeof def->trigger_callee, "%s", callee);
        const char *file = src_lex_file(token->file_id);
        (void)snprintf(def->trigger_file, sizeof def->trigger_file, "%s", file != NULL ? file : "");
        def->trigger_line = token->line;
    }
}

static bool annotate_stream_token(callers_def_t *def, const char *text, const callers_tok_t *token,
                                  const callers_tok_t *previous, uint32_t source_index)
{
    callers_context_t *context = callers_context();
    int promise = lex_promise_index(text, *token);
    if (promise < 0) {
        return true;
    }
    if (previous->len > 0U && callers_member_sign(text, previous->off)) {
        return true;
    }
    const char *name = context->promises[promise].name;
    if (lex_static_shadow(source_index, name)) {
        return true;
    }
    annotate_body_use(def, name, token);
    return true;
}

static bool annotate_function_body(src_lex_t *lex, const char *text, callers_def_t *def, uint32_t source_index,
                                   const char **error)
{
    uint32_t depth = 1U;
    callers_tok_t previous = {0U, 0U, 0U, 0U, 0U};
    for (;;) {
        callers_tok_t token;
        if (!next_callers_token(lex, &token)) {
            *error = "unterminated function body";
            return false;
        }
        if (token_word(text, token, "{")) {
            depth++;
        } else if (token_word(text, token, "}")) {
            depth--;
            if (depth == 0U) {
                return true;
            }
        }
        (void)annotate_stream_token(def, text, &token, &previous, source_index);
        previous = token;
    }
}

static callers_def_t *annotate_find_def(uint32_t source_index, const lex_header_t *header)
{
    callers_context_t *context = callers_context();
    for (uint32_t index = 0U; index < context->def_count; index++) {
        callers_def_t *def = &context->defs[index];
        if (def->source_index == source_index && def->offset == header->name_offset) {
            return def;
        }
    }
    return NULL;
}

static bool annotate_brace(src_lex_t *lex, const char *text, uint32_t header_count, uint32_t source_index,
                           const char **error)
{
    callers_context_t *context = callers_context();
    if (!parse_header(text, g_header_tokens, header_count, &g_header_info)) {
        *error = g_lex_error;
        return false;
    }
    bool is_function = g_header_info.parsed;
    if (is_function) {
        callers_def_t *def = annotate_find_def(source_index, &g_header_info);
        if (def != NULL) {
            return annotate_function_body(lex, text, def, source_index, error);
        }
    }
    if (!annotate_outside_tokens(text, g_header_tokens, header_count, source_index, false, error)) {
        return false;
    }
    if (!capture_body(lex, context->body, &context->body_count, error)) {
        return false;
    }
    return annotate_outside_tokens(text, context->body, context->body_count, source_index, true, error);
}

bool callers_lex_annotate_source(const char *text, size_t length, const char *shown_path, uint32_t source_index,
                                 const char **error)
{
    src_lex_t lex;
    callers_tok_t token;
    uint32_t header_count = 0U;
    src_lex_init(&lex, text, length, shown_path);
    while (next_callers_token(&lex, &token)) {
        if (token_word(text, token, "{")) {
            if (header_brace_is_aggregate(text, g_header_tokens, header_count)) {
                if (!append_header_token(&header_count, token, error) ||
                    !append_aggregate_header(&lex, text, &header_count, error)) {
                    return false;
                }
                continue;
            }
            if (!annotate_brace(&lex, text, header_count, source_index, error)) {
                return false;
            }
            header_count = 0U;
            continue;
        }
        if (token_word(text, token, ";") || token_word(text, token, "}")) {
            if (!annotate_outside_tokens(text, g_header_tokens, header_count, source_index, false, error)) {
                return false;
            }
            header_count = 0U;
            continue;
        }
        if (!append_header_token(&header_count, token, error)) {
            return false;
        }
    }
    return true;
}
