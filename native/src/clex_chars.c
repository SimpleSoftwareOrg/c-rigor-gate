#include "clex.h"

#include "unicode_normal.h"
#include "utf8.h"

struct points {
    uint32_t *items;
    size_t *starts;
    size_t *ends;
    size_t count;
};

static struct points empty_points(struct arena *arena, size_t capacity)
{
    struct points found;
    found.items = arena_allocate(arena, capacity * sizeof *found.items);
    found.starts = arena_allocate(arena, capacity * sizeof *found.starts);
    found.ends = arena_allocate(arena, capacity * sizeof *found.ends);
    found.count = 0;
    return found;
}

static struct points decoded(struct arena *arena, struct text bytes)
{
    struct points found = empty_points(arena, bytes.length + 1);
    size_t offset = 0;
    while (offset < bytes.length) {
        size_t begin = offset;
        size_t length = utf8_valid_length(bytes, offset);
        if (length > 0) {
            found.items[found.count] = (uint32_t)utf8_decode(bytes, offset, &length);
        } else {
            length = utf8_invalid_length(bytes, offset);
            found.items[found.count] = 0xFFFD;
        }
        found.starts[found.count] = begin;
        found.ends[found.count] = offset + length;
        found.count++;
        offset += length;
    }
    return found;
}

static struct points without_returns(struct arena *arena, struct points input)
{
    struct points found = empty_points(arena, input.count + 1);
    size_t index = input.count > 0 && input.items[0] == 0xFEFF ? 1 : 0;
    while (index < input.count) {
        uint32_t point = input.items[index];
        bool pair = point == '\r' && index + 1 < input.count && input.items[index + 1] == '\n';
        found.items[found.count] = point == '\r' ? '\n' : point;
        found.starts[found.count] = input.starts[index];
        found.ends[found.count] = pair ? input.ends[index + 1] : input.ends[index];
        found.count++;
        index += pair ? 2 : 1;
    }
    return found;
}

static uint32_t trigraph(const struct points *input, size_t index)
{
    static const char sources[] = "=/'()!<>-";
    static const char targets[] = "#\\^[]|{}~";
    if (index + 2 >= input->count || input->items[index] != '?' || input->items[index + 1] != '?') {
        return 0;
    }
    for (size_t i = 0; sources[i] != '\0'; i++) {
        if (input->items[index + 2] == (uint32_t)(unsigned char)sources[i]) {
            return (uint32_t)(unsigned char)targets[i];
        }
    }
    return 0;
}

static struct clex_chars with_trigraphs(struct arena *arena, struct points input)
{
    struct clex_chars chars;
    chars.points = arena_allocate(arena, (input.count + 1) * sizeof *chars.points);
    chars.lines = arena_allocate(arena, (input.count + 1) * sizeof *chars.lines);
    chars.raw_starts = arena_allocate(arena, (input.count + 1) * sizeof *chars.raw_starts);
    chars.raw_ends = arena_allocate(arena, (input.count + 1) * sizeof *chars.raw_ends);
    chars.count = 0;
    size_t index = 0;
    size_t line = 1;
    while (index < input.count) {
        uint32_t replaced = trigraph(&input, index);
        size_t last = replaced != 0 ? index + 2 : index;
        uint32_t point = replaced != 0 ? replaced : input.items[index];
        chars.points[chars.count] = point;
        chars.raw_starts[chars.count] = input.starts[index];
        chars.raw_ends[chars.count] = input.ends[last];
        chars.lines[chars.count++] = line;
        line += point == '\n' ? 1 : 0;
        index = last + 1;
    }
    return chars;
}

static bool splice_space(uint32_t point)
{
    return point == ' ' || point == '\t' || point == '\v' || point == '\f';
}

static size_t splice_end(const struct clex_chars *chars, size_t index)
{
    if (chars->points[index] != '\\') {
        return 0;
    }
    size_t ahead = index + 1;
    while (ahead < chars->count && splice_space(chars->points[ahead])) {
        ahead++;
    }
    return ahead < chars->count && chars->points[ahead] == '\n' ? ahead + 1 : 0;
}

static void copy_char(struct clex_chars *chars, size_t written, size_t index)
{
    chars->points[written] = chars->points[index];
    chars->lines[written] = chars->lines[index];
    chars->raw_starts[written] = chars->raw_starts[index];
    chars->raw_ends[written] = chars->raw_ends[index];
}

struct clex_chars clex_logical_chars(struct arena *arena, struct text bytes)
{
    struct clex_chars chars = with_trigraphs(arena, without_returns(arena, decoded(arena, bytes)));
    size_t written = 0;
    size_t index = 0;
    while (index < chars.count) {
        size_t end = splice_end(&chars, index);
        if (end != 0) {
            index = end;
            continue;
        }
        copy_char(&chars, written++, index++);
    }
    chars.count = written;
    return chars;
}

bool clex_is_blank(uint32_t point)
{
    return (point != '\n' && utf8_is_python_space(point)) || point == 0 || point == 0x180E;
}

bool clex_is_word(uint32_t point)
{
    return point == '_' || unicode_is_alnum(point);
}

bool clex_is_hex(uint32_t point)
{
    return (point >= '0' && point <= '9') || (point >= 'a' && point <= 'f') || (point >= 'A' && point <= 'F');
}

bool clex_is_name_start(uint32_t point)
{
    return (point >= 'a' && point <= 'z') || (point >= 'A' && point <= 'Z') || point == '_';
}

bool clex_is_name(uint32_t point)
{
    return clex_is_name_start(point) || (point >= '0' && point <= '9');
}
