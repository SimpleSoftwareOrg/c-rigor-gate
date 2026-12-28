#include "promise_discover.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct promise_word_scan {
    const char *source;
    size_t length;
    size_t position;
    bool line_start;
    size_t word_start;
    size_t word_length;
};

struct promise_marker_scan {
    const char *source;
    size_t length;
    size_t position;
};

struct promise_marker_reader {
    struct promise_discovery *reader;
    uint32_t count;
    size_t position;
    bool line_start;
};

static char promise_reserved_error[256];

static bool is_space(char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n' || value == '\f' || value == '\v';
}

static bool ident_start(char value)
{
    return value == '_' || (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
}

static bool ident_char(char value)
{
    return ident_start(value) || (value >= '0' && value <= '9');
}

static size_t skip_directive(const char *source, size_t length, size_t position)
{
    while (position < length && source[position] != '\n') {
        if (source[position] == '\\' && position + 1 < length && source[position + 1] == '\n') {
            position += 2;
        } else {
            position++;
        }
    }
    return position;
}

static size_t skip_quoted(const char *source, size_t length, size_t position, char quote)
{
    position++;
    while (position < length) {
        char value = source[position++];
        if (value == '\\' && position < length) {
            position++;
        } else if (value == quote) {
            return position;
        }
    }
    return position;
}

static size_t skip_ident(const char *source, size_t length, size_t position)
{
    while (position < length && ident_char(source[position])) {
        position++;
    }
    return position;
}

static bool quote_char(char value)
{
    return value == '"' || value == '\'';
}

static bool wide_char(char value)
{
    return value == 'L' || value == 'u' || value == 'U';
}

static size_t string_prefix_length(const char *source, size_t length, size_t position)
{
    if (position + 1 < length && wide_char(source[position]) && quote_char(source[position + 1])) {
        return 1;
    }
    if (position + 2 < length && source[position] == 'u' && source[position + 1] == '8' &&
        quote_char(source[position + 2])) {
        return 2;
    }
    return 0;
}

static bool string_prefix(const char *source, size_t length, size_t position, size_t *offset)
{
    size_t skip = string_prefix_length(source, length, position);
    if (skip == 0) {
        return false;
    }
    *offset = skip;
    return true;
}

static bool skip_string(struct promise_word_scan *scan, char value)
{
    size_t offset = 0;
    if (value == '"' || value == '\'') {
        scan->position = skip_quoted(scan->source, scan->length, scan->position, value);
        return true;
    }
    if (!string_prefix(scan->source, scan->length, scan->position, &offset)) {
        return false;
    }
    scan->position = skip_quoted(scan->source, scan->length, scan->position + offset,
                                 scan->source[scan->position + offset]);
    return true;
}

static bool skip_word_space(struct promise_word_scan *scan)
{
    char value = scan->source[scan->position];
    if (scan->line_start && value == '#') {
        scan->position = skip_directive(scan->source, scan->length, scan->position);
        return true;
    }
    if (!is_space(value)) {
        return false;
    }
    if (value == '\n') {
        scan->line_start = true;
    }
    scan->position++;
    return true;
}

static bool read_word_ident(struct promise_word_scan *scan)
{
    if (!ident_start(scan->source[scan->position])) {
        return false;
    }
    scan->line_start = false;
    scan->word_start = scan->position;
    scan->position = skip_ident(scan->source, scan->length, scan->position);
    scan->word_length = scan->position - scan->word_start;
    return true;
}

static bool number_digit(char value)
{
    return value >= '0' && value <= '9';
}

static bool exponent_char(char value)
{
    return value == 'e' || value == 'E' || value == 'p' || value == 'P';
}

static bool number_takes(struct promise_word_scan *scan, size_t start)
{
    char value = scan->source[scan->position];
    if (ident_char(value) || value == '.') {
        return true;
    }
    return (value == '+' || value == '-') && scan->position > start &&
           exponent_char(scan->source[scan->position - 1]);
}

static bool skip_number_token(struct promise_word_scan *scan)
{
    if (scan->position >= scan->length || !number_digit(scan->source[scan->position])) {
        return false;
    }
    size_t start = scan->position;
    while (scan->position < scan->length && number_takes(scan, start)) {
        scan->position++;
    }
    return true;
}

static bool next_word(struct promise_word_scan *scan)
{
    while (scan->position < scan->length) {
        char value = scan->source[scan->position];
        if (skip_word_space(scan)) {
            continue;
        }
        if (skip_string(scan, value)) {
            scan->line_start = false;
        } else if (read_word_ident(scan)) {
            return true;
        } else if (skip_number_token(scan)) {
            scan->line_start = false;
        } else {
            scan->line_start = false;
            scan->position++;
        }
    }
    return false;
}

static bool reserved_prefix(const char *name, size_t length)
{
    if (length >= 12 && memcmp(name, "ctest_prove_", 12) == 0) {
        return true;
    }
    if (length >= 12 && memcmp(name, "ctest_meets_", 12) == 0) {
        return true;
    }
    if (length >= 10 && memcmp(name, "ctest_cmp_", 10) == 0) {
        return true;
    }
    return false;
}

static void write_reserved_error(const char *name, size_t length)
{
    char word[PROMISE_DISCOVER_NAME_MAX];
    size_t copy = length < sizeof word - 1 ? length : sizeof word - 1;
    memcpy(word, name, copy);
    word[copy] = '\0';
    (void)snprintf(promise_reserved_error, sizeof promise_reserved_error,
                   "reserved runner identifier used in input: %s", word);
}

bool promise_reserved_names(const char *source, size_t length, const char **error)
{
    struct promise_word_scan scan = {source, length, 0, true, 0, 0};
    while (next_word(&scan)) {
        if (reserved_prefix(source + scan.word_start, scan.word_length)) {
            write_reserved_error(source + scan.word_start, scan.word_length);
            *error = promise_reserved_error;
            return false;
        }
    }
    return true;
}

static bool marker_word(struct promise_marker_scan *scan, const char *word)
{
    size_t length = strlen(word);
    if (scan->position + length > scan->length ||
        memcmp(scan->source + scan->position, word, length) != 0) {
        return false;
    }
    if (scan->position + length < scan->length && ident_char(scan->source[scan->position + length])) {
        return false;
    }
    scan->position += length;
    return true;
}

static void marker_space(struct promise_marker_scan *scan)
{
    while (scan->position < scan->length && is_space(scan->source[scan->position])) {
        scan->position++;
    }
}

static bool marker_keyword(struct promise_marker_scan *scan, const char *word)
{
    if (!marker_word(scan, word)) {
        return false;
    }
    marker_space(scan);
    return true;
}

static bool marker_prefix(struct promise_marker_scan *scan)
{
    static const char prefix[] = "ctest_promise_marker_";
    size_t length = sizeof prefix - 1U;
    if (scan->position + length >= scan->length ||
        memcmp(scan->source + scan->position, prefix, length) != 0) {
        return false;
    }
    scan->position += length;
    return true;
}

static bool marker_name(struct promise_marker_scan *scan, char *out_name)
{
    if (scan->position >= scan->length || !ident_start(scan->source[scan->position])) {
        return false;
    }
    size_t start = scan->position;
    scan->position = skip_ident(scan->source, scan->length, scan->position);
    size_t length = scan->position - start;
    if (length == 0 || length >= PROMISE_DISCOVER_NAME_MAX) {
        return false;
    }
    memcpy(out_name, scan->source + start, length);
    out_name[length] = '\0';
    return true;
}

static bool marker_symbol(struct promise_marker_scan *scan, char symbol)
{
    marker_space(scan);
    if (scan->position >= scan->length || scan->source[scan->position] != symbol) {
        return false;
    }
    scan->position++;
    return true;
}

static bool marker_bracket(struct promise_marker_scan *scan)
{
    return marker_symbol(scan, '[') && marker_symbol(scan, '1') &&
           marker_symbol(scan, ']') && marker_symbol(scan, ';');
}

static bool try_marker(const char *source, size_t length, size_t position, char *out_name)
{
    struct promise_marker_scan scan = {source, length, position};
    if (!marker_keyword(&scan, "extern") || !marker_keyword(&scan, "const") ||
        !marker_keyword(&scan, "char") || !marker_prefix(&scan) || !marker_name(&scan, out_name)) {
        return false;
    }
    marker_space(&scan);
    return marker_bracket(&scan);
}

static int compare_names(const void *left, const void *right)
{
    return strcmp((const char *)left, (const char *)right);
}

static bool has_name(char names[][PROMISE_DISCOVER_NAME_MAX], uint32_t count, const char *name)
{
    for (uint32_t index = 0; index < count; index++) {
        if (strcmp(names[index], name) == 0) {
            return true;
        }
    }
    return false;
}

static bool add_marker(struct promise_marker_reader *state, const char *found)
{
    if (has_name(state->reader->names, state->count, found)) {
        return true;
    }
    if (state->count >= PROMISE_DISCOVER_MAX_PROMISES) {
        *(state->reader->error) = "too many promises in one file";
        return false;
    }
    memcpy(state->reader->names[state->count], found, PROMISE_DISCOVER_NAME_MAX);
    state->count++;
    return true;
}

static bool marker_word_start(const struct promise_marker_reader *state)
{
    if (state->position == 0) {
        return true;
    }
    return !ident_char(state->reader->source[state->position - 1]);
}

static bool discover_marker(struct promise_marker_reader *state)
{
    char found[PROMISE_DISCOVER_NAME_MAX];
    if (!try_marker(state->reader->source, state->reader->length, state->position, found)) {
        return true;
    }
    return add_marker(state, found);
}

static void discover_plain(struct promise_marker_reader *state)
{
    char value = state->reader->source[state->position];
    if (value == '\n') {
        state->line_start = true;
    } else if (!is_space(value)) {
        state->line_start = false;
    }
    state->position++;
}

static bool discover_step(struct promise_marker_reader *state)
{
    const char *source = state->reader->source;
    char value = source[state->position];
    if (state->line_start && value == '#') {
        state->position = skip_directive(source, state->reader->length, state->position);
        return true;
    }
    if (value == '"' || value == '\'') {
        state->position = skip_quoted(source, state->reader->length, state->position, value);
        state->line_start = false;
        return true;
    }
    if (value == 'e' && marker_word_start(state)) {
        state->line_start = false;
        bool valid = discover_marker(state);
        state->position++;
        return valid;
    }
    discover_plain(state);
    return true;
}

static bool discover_loop(struct promise_marker_reader *state)
{
    while (state->position < state->reader->length) {
        if (!discover_step(state)) {
            return false;
        }
    }
    return true;
}

bool promise_discover_names(struct promise_discovery *reader)
{
    const char *error = NULL;
    if (!promise_reserved_names(reader->source, reader->length, &error)) {
        *(reader->error) = error;
        return false;
    }
    struct promise_marker_reader state = {reader, 0, 0, true};
    if (!discover_loop(&state)) {
        return false;
    }
    if (state.count == 0 && !reader->allow_empty) {
        *(reader->error) = "no promises found in input";
        return false;
    }
    qsort(reader->names, state.count, PROMISE_DISCOVER_NAME_MAX, compare_names);
    *(reader->count) = state.count;
    return true;
}
