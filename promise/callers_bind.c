#include "callers.h"

#include "source_lex.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char name[PROMISE_NAME_MAX];
    bool bad;
} callers_member_t;

static callers_member_t g_members[PROMISE_MAX_FIELDS];
static callers_tok_t g_given_header[CALLERS_HEADER_TOKENS];

static bool bind_token_word(const char *text, callers_tok_t token, const char *word)
{
    size_t length = strlen(word);
    return token.len == length && memcmp(text + token.off, word, length) == 0;
}

static bool bind_token_ident(callers_tok_t token)
{
    return token.kind == (uint8_t)SRC_TOK_IDENT;
}

static void copy_token(const char *text, callers_tok_t token, char *out, size_t cap)
{
    size_t length = token.len < cap - 1U ? token.len : cap - 1U;
    memcpy(out, text + token.off, length);
    out[length] = '\0';
}

static bool token_is_pointer_or_aggregate(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end)
{
    for (uint32_t index = start; index < end; index++) {
        callers_tok_t token = tokens[index];
        if (bind_token_word(text, token, "*") || bind_token_word(text, token, "[") ||
            bind_token_word(text, token, "(") || bind_token_word(text, token, ")") ||
            bind_token_word(text, token, "struct") || bind_token_word(text, token, "union")) {
            return true;
        }
    }
    return false;
}

static bool struct_tag_matches(const char *text, const callers_tok_t *header, uint32_t count, const char *tag)
{
    if (count != 2U || !bind_token_word(text, header[0], "struct")) {
        return false;
    }
    return bind_token_word(text, header[1], tag);
}

static bool capture_given_body(src_lex_t *lex, const char *text, callers_tok_t *body, uint32_t *body_count)
{
    uint32_t depth = 1U;
    *body_count = 0U;
    while (depth > 0U) {
        src_tok_t inner_source;
        if (!src_lex_next(lex, &inner_source) || inner_source.kind == SRC_TOK_EOF) {
            return false;
        }
        if (inner_source.kind == SRC_TOK_DIRECTIVE) {
            continue;
        }
        callers_tok_t inner = {inner_source.off, inner_source.len, inner_source.line, inner_source.file_id,
                               (uint8_t)inner_source.kind};
        if (bind_token_word(text, inner, "{")) {
            depth++;
        } else if (bind_token_word(text, inner, "}")) {
            depth--;
            if (depth == 0U) {
                return true;
            }
        }
        if (*body_count >= CALLERS_BODY_TOKENS) {
            return false;
        }
        body[(*body_count)++] = inner;
    }
    return true;
}

static bool skip_given_block(src_lex_t *lex, const char *text)
{
    uint32_t depth = 1U;
    while (depth > 0U) {
        src_tok_t skip_source;
        if (!src_lex_next(lex, &skip_source) || skip_source.kind == SRC_TOK_EOF) {
            return false;
        }
        if (skip_source.kind == SRC_TOK_DIRECTIVE) {
            continue;
        }
        if (skip_source.kind == SRC_TOK_PUNCT && text[skip_source.off] == '{') {
            depth++;
        } else if (skip_source.kind == SRC_TOK_PUNCT && text[skip_source.off] == '}') {
            depth--;
        }
    }
    return true;
}

static bool given_body_start(const char *text, callers_tok_t *body, uint32_t *body_count, const char *tag,
                             src_lex_t *lex)
{
    callers_tok_t *header = g_given_header;
    uint32_t header_count = 0U;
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
        callers_tok_t current = {source.off, source.len, source.line, source.file_id, (uint8_t)source.kind};
        if (bind_token_word(text, current, "{")) {
            if (header_count == 2U && struct_tag_matches(text, header, header_count, tag)) {
                return capture_given_body(lex, text, body, body_count);
            }
            if (!skip_given_block(lex, text)) {
                return false;
            }
            header_count = 0U;
            continue;
        }
        if (bind_token_word(text, current, ";") || bind_token_word(text, current, "}")) {
            header_count = 0U;
            continue;
        }
        if (header_count < CALLERS_HEADER_TOKENS) {
            header[header_count++] = current;
        }
    }
}

static bool find_given_body(const char *text, size_t length, const char *shown_path, const char *tag,
                            callers_tok_t *body, uint32_t *body_count)
{
    src_lex_t lex;
    src_lex_init(&lex, text, length, shown_path);
    return given_body_start(text, body, body_count, tag, &lex);
}

static bool member_is_pointer_or_aggregate(const char *text, const callers_tok_t *tokens, uint32_t start,
                                           uint32_t end)
{
    return token_is_pointer_or_aggregate(text, tokens, start, end);
}

static int member_name_index(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end)
{
    int name_index = -1;
    for (uint32_t scan = start; scan < end; scan++) {
        if (!bind_token_ident(tokens[scan]) || bind_token_word(text, tokens[scan], "struct") ||
            bind_token_word(text, tokens[scan], "union") || bind_token_word(text, tokens[scan], "enum")) {
            continue;
        }
        bool tag = scan > start && (bind_token_word(text, tokens[scan - 1U], "struct") ||
                                    bind_token_word(text, tokens[scan - 1U], "union"));
        if (!tag) {
            name_index = (int)scan;
        }
    }
    return name_index;
}

static bool record_member(const char *text, const callers_tok_t *tokens, uint32_t start, uint32_t end,
                          callers_member_t *members, uint32_t *member_count)
{
    if (start >= end || *member_count >= PROMISE_MAX_FIELDS) {
        return true;
    }
    int name_index = member_name_index(text, tokens, start, end);
    if (name_index < 0) {
        return true;
    }
    callers_member_t *member = &members[(*member_count)++];
    copy_token(text, tokens[name_index], member->name, sizeof member->name);
    member->bad = member_is_pointer_or_aggregate(text, tokens, start, end);
    return true;
}

static void advance_depth(const char *text, callers_tok_t token, uint32_t *depth)
{
    if (bind_token_word(text, token, "(") || bind_token_word(text, token, "[")) {
        (*depth)++;
    } else if ((bind_token_word(text, token, ")") || bind_token_word(text, token, "]")) && *depth > 0U) {
        (*depth)--;
    }
}

static bool collect_members(const char *text, const callers_tok_t *tokens, uint32_t count,
                            callers_member_t *members, uint32_t *member_count)
{
    uint32_t start = 0U;
    uint32_t depth = 0U;
    *member_count = 0U;
    for (uint32_t index = 0U; index <= count; index++) {
        bool at_end = index == count;
        if (!at_end) {
            advance_depth(text, tokens[index], &depth);
        }
        if (!at_end && !(depth == 0U && bind_token_word(text, tokens[index], ";"))) {
            continue;
        }
        if (!record_member(text, tokens, start, index, members, member_count)) {
            return false;
        }
        start = index + 1U;
    }
    return true;
}

bool callers_binding_check_members(const char *text, size_t length, const char *shown_path, const char *promise_name,
                                   const callers_binding_t *binding, const char **error)
{
    char tag[PROMISE_NAME_MAX];
    callers_context_t *context = callers_context();
    uint32_t body_count = 0U;
    callers_member_t *members = g_members;
    uint32_t member_count = 0U;
    if (!binding->valid) {
        return true;
    }
    (void)snprintf(tag, sizeof tag, "%s_given", promise_name);
    if (!find_given_body(text, length, shown_path, tag, context->body, &body_count)) {
        return true;
    }
    if (!collect_members(text, context->body, body_count, members, &member_count)) {
        return true;
    }
    for (uint32_t argument = 0U; argument < binding->arg_count; argument++) {
        for (uint32_t member = 0U; member < member_count; member++) {
            if (strcmp(members[member].name, binding->args[argument].member) == 0 && members[member].bad) {
                *error = "pointer, array or struct argument";
                return false;
            }
        }
    }
    return true;
}

bool callers_discover_promises(const char *text, size_t length, char names[][PROMISE_NAME_MAX], uint32_t *count,
                               const char **error)
{
    return promise_discover(text, length, names, count, error);
}
