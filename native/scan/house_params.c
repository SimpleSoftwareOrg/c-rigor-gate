#include "house_params.h"

#include "tokens.h"

#include <ctype.h>

struct param_span {
    size_t start;
    size_t end;
};

struct list_walk {
    const struct param_tok *tokens;
    struct param_sink sink;
};

static size_t num_span(struct text line, size_t offset)
{
    size_t end = offset;
    while (end < line.length && (isalnum((unsigned char)line.bytes[end]) || line.bytes[end] == '_' || line.bytes[end] == '.')) {
        end++;
    }
    return end - offset;
}

static size_t tok_span(struct text line, size_t offset, bool *is_ident)
{
    unsigned char byte = (unsigned char)line.bytes[offset];
    *is_ident = isalpha(byte) || byte == '_';
    if (*is_ident) {
        return identifier_length(line, offset);
    }
    if (isdigit(byte)) {
        return num_span(line, offset);
    }
    bool arrow = offset + 1 < line.length && line.bytes[offset] == '-' && line.bytes[offset + 1] == '>';
    return arrow ? 2 : 1;
}

void house_tokenize_line(struct arena *arena, struct list *tokens, struct text line, long long line_no)
{
    for (size_t offset = 0; offset < line.length;) {
        char byte = line.bytes[offset];
        if (byte == ' ' || byte == '\t' || byte == '\r') {
            offset++;
            continue;
        }
        bool is_ident = false;
        size_t length = tok_span(line, offset, &is_ident);
        struct text word = {arena_copy(arena, line.bytes + offset, length), length};
        struct param_tok *slot = list_add(arena, tokens, sizeof *slot);
        *slot = (struct param_tok){word, line_no, is_ident};
        offset += length;
    }
}

static size_t matching_close(const struct param_tok *tokens, struct param_span span, const char *left, const char *right)
{
    size_t depth = 1;
    for (size_t index = span.start + 1; index < span.end; index++) {
        if (text_is(tokens[index].word, left)) {
            depth++;
        } else if (text_is(tokens[index].word, right) && --depth == 0) {
            return index;
        }
    }
    return span.end;
}

static bool is_tag_keyword(struct text word)
{
    return text_is(word, "struct") || text_is(word, "union") || text_is(word, "enum");
}

static bool is_bad_param_op(struct text word)
{
    static const char *const ops[] = {"+", "-", "/", "%", "&", "|", "^", "~", "!", "=", "<", ">", "?", ":", ".", "->", "(", ")"};
    for (size_t index = 0; index < sizeof ops / sizeof ops[0]; index++) {
        if (text_is(word, ops[index])) {
            return true;
        }
    }
    return false;
}

static size_t skip_attr_or_array(const struct param_tok *tokens, size_t index, size_t end, bool *skipped)
{
    *skipped = false;
    bool is_attr = text_is(tokens[index].word, "__attribute__") && index + 1 < end && text_is(tokens[index + 1].word, "(");
    if (is_attr) {
        *skipped = true;
        return matching_close(tokens, (struct param_span){index + 1, end}, "(", ")") + 1;
    }
    if (text_is(tokens[index].word, "[")) {
        *skipped = true;
        return matching_close(tokens, (struct param_span){index, end}, "[", "]") + 1;
    }
    return index;
}

static bool is_short_param_name(const struct param_tok *tokens, size_t count, size_t prev, size_t last)
{
    struct text word = tokens[last].word;
    bool short_id = count >= 2 && tokens[last].is_ident && word.length > 0 && word.length < 3;
    return short_id && !is_tag_keyword(tokens[prev].word) && !text_is(word, "do") && !text_is(word, "if");
}

static void check_plain_param(const struct param_tok *tokens, struct param_span span, struct param_sink sink)
{
    size_t count = 0, last = span.start, prev = span.start;
    bool skipped = false;
    for (size_t index = span.start; index < span.end;) {
        size_t next = skip_attr_or_array(tokens, index, span.end, &skipped);
        if (skipped) {
            index = next;
            continue;
        }
        if (is_bad_param_op(tokens[index].word)) {
            return;
        }
        prev = last;
        last = index++;
        count++;
    }
    if (is_short_param_name(tokens, count, prev, last)) {
        sink.emit(sink.state, tokens[last].word, tokens[last].line);
    }
}

static bool is_fn_ptr_open(const struct param_tok *tokens, size_t open, size_t count)
{
    if (open + 2 >= count || !text_is(tokens[open + 1].word, "*")) {
        return false;
    }
    size_t close = matching_close(tokens, (struct param_span){open, count}, "(", ")");
    return close + 1 < count && text_is(tokens[close + 1].word, "(");
}

static bool has_nested_paren(const struct param_tok *tokens, struct param_span span)
{
    bool skipped = false;
    for (size_t index = span.start; index < span.end;) {
        size_t next = skip_attr_or_array(tokens, index, span.end, &skipped);
        if (!skipped && text_is(tokens[index].word, "(")) {
            return true;
        }
        index = skipped ? next : index + 1;
    }
    return false;
}

static void push_part(struct list_walk *walk, struct param_span part)
{
    if (!has_nested_paren(walk->tokens, part)) {
        check_plain_param(walk->tokens, part, walk->sink);
    }
}

static size_t step_depth(const struct param_tok *tok, size_t depth)
{
    if (text_is(tok->word, "(") || text_is(tok->word, "[")) {
        return depth + 1;
    }
    if (depth > 0 && (text_is(tok->word, ")") || text_is(tok->word, "]"))) {
        return depth - 1;
    }
    return depth;
}

static void scan_span(struct list_walk *walk, struct param_span span)
{
    size_t start = span.start;
    size_t depth = 0;
    for (size_t index = span.start; index <= span.end; index++) {
        bool at_end = index == span.end;
        if (!at_end && depth == 0 && text_is(walk->tokens[index].word, ",")) {
            push_part(walk, (struct param_span){start, index});
            start = index + 1;
        } else if (at_end) {
            push_part(walk, (struct param_span){start, index});
        } else {
            depth = step_depth(&walk->tokens[index], depth);
        }
    }
}

static bool is_bare_fn_open(const struct param_tok *tokens, size_t open, size_t count, size_t depth)
{
    bool is_td = depth == 0 && count > 0 && text_is(tokens[0].word, "typedef");
    bool follows = open > 0 && tokens[open - 1].is_ident && !is_tag_keyword(tokens[open - 1].word);
    return follows && !text_is(tokens[open - 1].word, "__attribute__") && (is_td || depth > 0);
}

static void check_open_paren(struct list_walk *walk, size_t open, size_t count, size_t depth)
{
    size_t close = matching_close(walk->tokens, (struct param_span){open, count}, "(", ")");
    if (is_fn_ptr_open(walk->tokens, open, count) && close + 1 < count) {
        size_t pclose = matching_close(walk->tokens, (struct param_span){close + 1, count}, "(", ")");
        scan_span(walk, (struct param_span){close + 2, pclose});
    } else if (is_bare_fn_open(walk->tokens, open, count, depth)) {
        scan_span(walk, (struct param_span){open + 1, close});
    }
}

void house_scan_params(const struct param_tok *tokens, size_t count, struct param_sink sink)
{
    struct list_walk walk = {tokens, sink};
    size_t depth = 0;
    for (size_t index = 0; index < count; index++) {
        if (text_is(tokens[index].word, "(")) {
            check_open_paren(&walk, index, count, depth);
            depth++;
        } else if (depth > 0 && text_is(tokens[index].word, ")")) {
            depth--;
        }
    }
}
