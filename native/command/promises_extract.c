#include "promises_extract.h"

#include "buffer.h"
#include "decoupling_scan.h"
#include "decoupling_strip.h"
#include "utf8.h"

#include <string.h>

static bool is_ident_text(struct text word)
{
    if (word.length == 0 || !clex_is_name_start((unsigned char)word.bytes[0])) {
        return false;
    }
    for (size_t i = 1; i < word.length; i++) {
        if (!clex_is_name((unsigned char)word.bytes[i])) {
            return false;
        }
    }
    return true;
}

bool promises_dir_of(struct text path, struct text *dir)
{
    size_t start = 0;
    for (size_t i = 0; i < path.length; i++) {
        if (path.bytes[i] != '/') {
            continue;
        }
        struct text segment = {path.bytes + start, i - start};
        if (text_is(segment, "promises")) {
            *dir = (struct text){path.bytes, i};
            return true;
        }
        start = i + 1;
    }
    return false;
}

bool promises_is_c_file(struct text path)
{
    return text_ends_with(path, text_of(".c"));
}

bool promises_is_code_file(struct text path)
{
    return text_ends_with(path, text_of(".c")) || text_ends_with(path, text_of(".h")) || text_ends_with(path, text_of(".inc"));
}

struct name_scan {
    struct arena *arena;
    struct buffer found;
    struct text candidate;
    int step;
};

static struct text encode_points(struct arena *arena, const uint32_t *points, size_t count)
{
    char *bytes = arena_allocate(arena, count + 1);
    for (size_t i = 0; i < count; i++) {
        bytes[i] = (char)points[i];
    }
    return (struct text){bytes, count};
}

static size_t stripped_token_end(const struct stripped_line *line, size_t offset)
{
    size_t end = offset + 1;
    if (clex_is_name_start(line->points[offset])) {
        while (end < line->count && clex_is_name(line->points[end])) {
            end++;
        }
    }
    return end;
}

static void step_name_scan(struct name_scan *scan, struct text token)
{
    if (scan->step == 1 && text_is(token, "(")) {
        scan->step = 2;
        return;
    }
    if (scan->step == 2 && is_ident_text(token)) {
        scan->candidate = token;
        scan->step = 3;
        return;
    }
    if (scan->step == 3 && text_is(token, ")")) {
        buffer_add(&scan->found, (const char *)&scan->candidate, sizeof scan->candidate);
        scan->step = 0;
        return;
    }
    scan->step = text_is(token, "PROMISE") ? 1 : 0;
}

static void scan_name_line(struct name_scan *scan, const struct stripped_line *line)
{
    if (stripped_directive(line) != 0) {
        return;
    }
    size_t offset = 0;
    while (offset < line->count) {
        if (utf8_is_python_space(line->points[offset])) {
            offset++;
            continue;
        }
        size_t end = stripped_token_end(line, offset);
        struct text token = encode_points(scan->arena, line->points + offset, end - offset);
        step_name_scan(scan, token);
        offset = end;
    }
}

static struct text_set extract_names(struct arena *arena, const struct clex_nfa *lexer, struct text source)
{
    struct arena scratch;
    struct name_scan scan = {arena, {NULL, NULL, 0, 0}, {NULL, 0}, 0};
    struct stripped_line line = {NULL, 0, 0};
    struct text_set result;
    arena_open(&scratch);
    buffer_start(&scan.found, &scratch);
    scan.arena = &scratch;
    struct stripped text = decoupling_strip(&scratch, lexer, source, false);
    while (stripped_next_line(&text, &line)) {
        scan_name_line(&scan, &line);
    }
    size_t count = scan.found.length / sizeof(struct text);
    struct text *raw = (struct text *)(void *)scan.found.bytes;
    struct text *copied = arena_allocate(arena, (count + 1) * sizeof *copied);
    for (size_t i = 0; i < count; i++) {
        copied[i] = (struct text){arena_copy(arena, raw[i].bytes, raw[i].length), raw[i].length};
    }
    arena_close(&scratch);
    text_set_build(arena, copied, count, &result);
    return result;
}

static struct text next_word(struct text text, size_t *offset)
{
    while (*offset < text.length && text.bytes[*offset] == ' ') {
        (*offset)++;
    }
    size_t start = *offset;
    while (*offset < text.length && text.bytes[*offset] != ' ') {
        (*offset)++;
    }
    return (struct text){text.bytes + start, *offset - start};
}

static bool skip_one_marker(struct text *decl)
{
    size_t offset = 0;
    struct text macro = next_word(*decl, &offset);
    struct text open = next_word(*decl, &offset);
    struct text name = next_word(*decl, &offset);
    struct text close = next_word(*decl, &offset);
    if (!text_is(macro, "PROMISE") || !text_is(open, "(") || !is_ident_text(name) || !text_is(close, ")")) {
        return false;
    }
    size_t after = offset;
    struct text maybe_semi = next_word(*decl, &after);
    offset = text_is(maybe_semi, ";") ? after : offset;
    while (offset < decl->length && decl->bytes[offset] == ' ') {
        offset++;
    }
    *decl = (struct text){decl->bytes + offset, decl->length - offset};
    return true;
}

static struct text strip_markers(struct text decl, bool *is_marker)
{
    bool saw = false;
    while (skip_one_marker(&decl)) {
        saw = true;
    }
    *is_marker = saw && decl.length == 0;
    return decl;
}

struct def_scan {
    struct text previous;
    struct text candidate;
    size_t depth;
    bool await_body;
};

static bool is_open_brace(struct text word)
{
    return text_is(word, "(") || text_is(word, "{");
}

static bool is_close_brace(struct text word)
{
    return text_is(word, ")") || text_is(word, "}");
}

static void step_brace(struct def_scan *scan, struct text word, bool is_open)
{
    if (is_open) {
        if (scan->depth == 0 && text_is(word, "(")) {
            scan->candidate = scan->previous;
        }
        scan->depth++;
        return;
    }
    if (scan->depth > 0) {
        scan->depth--;
        scan->await_body = scan->depth == 0 && text_is(word, ")");
    }
}

static bool step_def_scan(struct def_scan *scan, struct text word, struct text *def_name)
{
    bool is_open = is_open_brace(word);
    bool is_close = is_close_brace(word);
    if (scan->await_body && text_is(word, "{") && scan->candidate.length > 0) {
        *def_name = scan->candidate;
        return true;
    }
    scan->await_body = false;
    if (is_open || is_close) {
        step_brace(scan, word, is_open);
        return false;
    }
    scan->previous = scan->depth == 0 && is_ident_text(word) ? word : (struct text){NULL, 0};
    return false;
}

static bool find_def_name(struct text decl, struct text *def_name)
{
    if (text_starts_with(decl, text_of("# "))) {
        return false;
    }
    struct def_scan scan = {{NULL, 0}, {NULL, 0}, 0, false};
    size_t offset = 0;
    while (offset < decl.length) {
        struct text word = next_word(decl, &offset);
        if (step_def_scan(&scan, word, def_name)) {
            return true;
        }
    }
    return false;
}

static size_t skip_display_space(struct text value, size_t offset)
{
    while (offset < value.length) {
        char byte = value.bytes[offset];
        if (byte != ' ' && byte != '\t' && byte != '\n' && byte != '\r' && byte != '\f' && byte != '\v') {
            break;
        }
        offset++;
    }
    return offset;
}

static bool display_word(struct text value, size_t offset, const char *word)
{
    size_t length = strlen(word);
    if (offset + length > value.length) {
        return false;
    }
    return memcmp(value.bytes + offset, word, length) == 0;
}

static size_t display_name_end(struct text value, size_t offset)
{
    if (offset >= value.length || !clex_is_name_start((unsigned char)value.bytes[offset])) {
        return offset;
    }
    offset++;
    while (offset < value.length && clex_is_name((unsigned char)value.bytes[offset])) {
        offset++;
    }
    return offset;
}

static bool marker_size_end(struct text value, size_t offset, size_t *after)
{
    offset = skip_display_space(value, offset + 1);
    size_t name_end = display_name_end(value, offset);
    if (name_end == offset) {
        return false;
    }
    offset = skip_display_space(value, name_end);
    if (offset >= value.length || value.bytes[offset] != ')') {
        return false;
    }
    offset = skip_display_space(value, offset + 1);
    if (offset < value.length && value.bytes[offset] == ';') {
        offset = skip_display_space(value, offset + 1);
    }
    *after = offset;
    return true;
}

static bool skip_display_marker(struct text *value)
{
    size_t offset = skip_display_space(*value, 0);
    if (!display_word(*value, offset, "PROMISE")) {
        return false;
    }
    offset = skip_display_space(*value, offset + 7);
    if (offset >= value->length || value->bytes[offset] != '(') {
        return false;
    }
    size_t after = offset;
    if (!marker_size_end(*value, offset, &after)) {
        return false;
    }
    *value = (struct text){value->bytes + after, value->length - after};
    return true;
}

static struct text strip_display_markers(struct text value)
{
    while (skip_display_marker(&value)) {
    }
    return value;
}

void promises_extract_file(struct arena *arena, const struct clex_nfa *lexer, struct text source, struct promise_file_data *data)
{
    struct source_declarations raw = decoupling_declarations(arena, lexer, source);
    data->decls = arena_allocate(arena, (raw.count + 1) * sizeof *data->decls);
    data->decl_count = raw.count;
    for (size_t i = 0; i < raw.count; i++) {
        bool is_marker = false;
        struct text text = strip_markers(raw.items[i].text, &is_marker);
        struct text display = strip_display_markers(raw.items[i].display);
        struct text def_name = {NULL, 0};
        if (!is_marker) {
            find_def_name(text, &def_name);
        }
        data->decls[i] = (struct promise_decl){text, display, def_name, is_marker};
    }
    if (data->is_source) {
        data->names = extract_names(arena, lexer, source);
    } else {
        data->names = (struct text_set){NULL, 0};
    }
}

static bool matches_suffix(struct text def_name, struct text name, const char *suffix)
{
    struct text tail = text_of(suffix);
    return def_name.length == name.length + tail.length && text_starts_with(def_name, name) && text_ends_with(def_name, tail);
}

static bool is_own_decl(const struct promise_decl *decl, struct text name)
{
    return matches_suffix(decl->def_name, name, "_requires") || matches_suffix(decl->def_name, name, "_ensures");
}

static void collect_suffix(const struct promise_file_data *data, struct text name, const char *suffix, struct buffer *out)
{
    for (size_t i = 0; i < data->decl_count; i++) {
        if (matches_suffix(data->decls[i].def_name, name, suffix)) {
            buffer_add(out, (const char *)&data->decls[i].text, sizeof(struct text));
        }
    }
}

static void collect_shown(const struct promise_file_data *data, struct text name, const char *suffix, struct buffer *out)
{
    for (size_t i = 0; i < data->decl_count; i++) {
        if (matches_suffix(data->decls[i].def_name, name, suffix)) {
            buffer_add(out, (const char *)&data->decls[i].display, sizeof(struct text));
        }
    }
}

struct promise_lines promises_text_of(struct arena *arena, const struct promise_file_data *data, struct text name)
{
    static const char *const suffixes[] = {"_requires", "_ensures"};
    struct buffer tokens;
    struct buffer shown;
    buffer_start(&tokens, arena);
    buffer_start(&shown, arena);
    for (size_t i = 0; i < 2; i++) {
        collect_suffix(data, name, suffixes[i], &tokens);
        collect_shown(data, name, suffixes[i], &shown);
    }
    return (struct promise_lines){{(struct text *)(void *)tokens.bytes, tokens.length / sizeof(struct text)},
                                  {(struct text *)(void *)shown.bytes, shown.length / sizeof(struct text)}};
}

bool promises_lists_equal(struct text_list left, struct text_list right)
{
    if (left.count != right.count) {
        return false;
    }
    for (size_t i = 0; i < left.count; i++) {
        if (!text_equal(left.items[i], right.items[i])) {
            return false;
        }
    }
    return true;
}

static size_t next_other_decl(const struct promise_file_data *data, size_t index, struct text name)
{
    while (index < data->decl_count && (data->decls[index].is_marker || is_own_decl(&data->decls[index], name))) {
        index++;
    }
    return index;
}

bool promises_others_equal(const struct promise_file_data *left, const struct promise_file_data *right, struct text name)
{
    if (text_equal(left->blob, right->blob)) {
        return true;
    }
    size_t left_index = next_other_decl(left, 0, name);
    size_t right_index = next_other_decl(right, 0, name);
    while (left_index < left->decl_count && right_index < right->decl_count) {
        if (!text_equal(left->decls[left_index].text, right->decls[right_index].text)) {
            return false;
        }
        left_index = next_other_decl(left, left_index + 1, name);
        right_index = next_other_decl(right, right_index + 1, name);
    }
    return left_index == left->decl_count && right_index == right->decl_count;
}

static bool same_names(const struct text_set *left, const struct text_set *right)
{
    if (left->count != right->count) {
        return false;
    }
    for (size_t i = 0; i < left->count; i++) {
        if (!text_equal(left->items[i], right->items[i])) {
            return false;
        }
    }
    return true;
}

static size_t next_non_marker(const struct promise_file_data *data, size_t index)
{
    while (index < data->decl_count && data->decls[index].is_marker) {
        index++;
    }
    return index;
}

bool promises_file_equal(const struct promise_file_data *left, const struct promise_file_data *right)
{
    if (text_equal(left->blob, right->blob)) {
        return true;
    }
    if (!left->is_code || !right->is_code || !same_names(&left->names, &right->names)) {
        return false;
    }
    size_t left_index = next_non_marker(left, 0);
    size_t right_index = next_non_marker(right, 0);
    while (left_index < left->decl_count && right_index < right->decl_count) {
        if (!text_equal(left->decls[left_index].text, right->decls[right_index].text)) {
            return false;
        }
        left_index = next_non_marker(left, left_index + 1);
        right_index = next_non_marker(right, right_index + 1);
    }
    return left_index == left->decl_count && right_index == right->decl_count;
}
