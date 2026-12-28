#include "decoupling_strip.h"

#include "buffer.h"

#include <string.h>

struct strip_state {
    struct stripped *out;
    struct text input;
    const struct clex_chars *chars;
    struct buffer clean;
};

static struct text raw_at(const struct strip_state *state, const struct clex_piece *piece, size_t offset)
{
    size_t place = (size_t)(piece->points - state->chars->points) + offset;
    size_t start = state->chars->raw_starts[place];
    return (struct text){state->input.bytes + start, state->chars->raw_ends[place] - start};
}

static void push_point(struct strip_state *state, uint32_t point, struct text raw)
{
    struct stripped *out = state->out;
    size_t start = state->clean.length;
    buffer_add(&state->clean, raw.bytes, raw.length);
    out->points[out->count] = point;
    out->raw_starts[out->count] = start;
    out->raw_ends[out->count] = state->clean.length;
    out->count++;
}

static void push_synthetic(struct strip_state *state, uint32_t point)
{
    char byte = (char)point;
    push_point(state, point, (struct text){&byte, 1});
}

static struct text without_nul(struct arena *arena, struct text source)
{
    if (source.length == 0 || memchr(source.bytes, '\0', source.length) == NULL) {
        return source;
    }
    char *copy = arena_copy(arena, source.bytes, source.length);
    for (size_t i = 0; i < source.length; i++) {
        copy[i] = copy[i] == '\0' ? ' ' : copy[i];
    }
    return (struct text){copy, source.length};
}

static void add_new_lines(struct strip_state *state, const struct clex_piece *piece, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (i == 0 && piece->kind == CLEX_NEWLINE && piece->count > 0) {
            push_point(state, '\n', raw_at(state, piece, 0));
        } else {
            push_synthetic(state, '\n');
        }
    }
    state->out->line += count;
}

static void add_comment(struct strip_state *state, const struct clex_piece *piece)
{
    push_point(state, ' ', (struct text){NULL, 0});
    size_t lines = 0;
    for (size_t i = 0; i < piece->count; i++) {
        lines += piece->points[i] == '\n' ? 1 : 0;
    }
    add_new_lines(state, piece, lines);
}

static void add_raw_chars(struct strip_state *state, const struct clex_piece *piece)
{
    for (size_t i = 0; i < piece->count; i++) {
        push_point(state, piece->points[i], raw_at(state, piece, i));
    }
}

static void add_literal_quotes(struct strip_state *state, const struct clex_piece *piece)
{
    push_synthetic(state, piece->points[0]);
    push_synthetic(state, piece->points[0]);
}

static void add_piece(struct strip_state *state, const struct clex_piece *piece, bool literals)
{
    if (piece->kind == CLEX_NEWLINE) {
        add_new_lines(state, piece, piece->line + 1 - state->out->line);
    } else if (piece->kind == CLEX_COMMENT || piece->kind == CLEX_OPEN) {
        add_comment(state, piece);
    } else if (piece->kind == CLEX_LITERAL && !literals) {
        add_literal_quotes(state, piece);
    } else if (piece->kind != CLEX_RAW || literals) {
        add_raw_chars(state, piece);
    }
}

struct stripped decoupling_strip(struct arena *arena, const struct clex_nfa *nfa, struct text source, bool literals)
{
    struct clex_reader reader;
    struct clex_piece piece;
    clex_open(&reader, arena, nfa, without_nul(arena, source));
    size_t lines = reader.chars.count == 0 ? 0 : reader.chars.lines[reader.chars.count - 1];
    size_t capacity = 2 * reader.chars.count + lines + 1;
    struct stripped out = {arena_allocate(arena, capacity * sizeof *out.points),
                           arena_allocate(arena, capacity * sizeof *out.raw_starts),
                           arena_allocate(arena, capacity * sizeof *out.raw_ends), {NULL, 0}, 0, 1};
    struct strip_state state = {&out, source, &reader.chars, {NULL, NULL, 0, 0}};
    buffer_start(&state.clean, arena);
    while (clex_next(&reader, &piece)) {
        add_piece(&state, &piece, literals);
    }
    out.clean = buffer_text(&state.clean);
    return out;
}

bool stripped_next_line(const struct stripped *text, struct stripped_line *line)
{
    const uint32_t *end = text->points + text->count;
    if (line->points != NULL && line->points + line->count == end) {
        return false;
    }
    line->points = line->points == NULL ? text->points : line->points + line->count + 1;
    line->count = 0;
    line->number++;
    while (line->points + line->count < end && line->points[line->count] != '\n') {
        line->count++;
    }
    return true;
}

size_t stripped_directive(const struct stripped_line *line)
{
    size_t hash = clex_hash_end(line->points, line->count, clex_space_end(line->points, line->count, 0));
    return hash == 0 ? 0 : clex_space_end(line->points, line->count, hash);
}
