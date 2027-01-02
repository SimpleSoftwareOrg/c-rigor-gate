#include "product_lines.h"

#include "pytext.h"
#include "sha256.h"

#include <stdlib.h>

enum { LINES_PER_DIGEST = 32, CONFIGURATION_DIGITS = 16 };

struct product_line {
    struct text text;
    struct place place;
    size_t order;
};

static bool is_hexadecimal(char byte)
{
    return (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f');
}

static long long first_of_part(long long line)
{
    return line - (line - 1) % LINES_PER_DIGEST;
}

void product_lines_add(struct arena *arena, struct list *lines, struct text line, const struct place *place)
{
    struct text stripped = pytext_strip(line);
    if (stripped.length == 0) {
        return;
    }
    struct product_line *added = list_add(arena, lines, sizeof *added);
    added->text = stripped;
    added->place = *place;
    added->order = lines->count;
}

static int compare_parts(const struct product_line *left, const struct product_line *right)
{
    long long first = first_of_part(left->place.line);
    long long second = first_of_part(right->place.line);
    int order = text_compare(left->place.file, right->place.file);
    return order != 0 ? order : (first > second) - (first < second);
}

static int compare_lines(const void *left, const void *right)
{
    const struct product_line *first = left;
    const struct product_line *second = right;
    int order = compare_parts(first, second);
    return order != 0 ? order : (first->order > second->order) - (first->order < second->order);
}

static bool is_configuration(struct text text, size_t slash)
{
    size_t end = slash + CONFIGURATION_DIGITS + 1;
    if (end >= text.length || text.bytes[slash] != '/' || text.bytes[end] != '/') {
        return false;
    }
    size_t digits = 0;
    while (digits < CONFIGURATION_DIGITS && is_hexadecimal(text.bytes[slash + 1 + digits])) {
        digits++;
    }
    return digits == CONFIGURATION_DIGITS;
}

static void add_line(struct buffer *part, const struct product_line *line)
{
    buffer_add_signed(part, line->place.line);
    buffer_add_byte(part, ' ');
    for (size_t i = 0; i < line->text.length; i++) {
        buffer_add_byte(part, line->text.bytes[i]);
        i += is_configuration(line->text, i) ? CONFIGURATION_DIGITS : 0;
    }
    buffer_add_byte(part, '\n');
}

static void add_digest(struct arena *arena, struct list *digests, struct buffer *part, struct place place)
{
    struct place start = {place.file, first_of_part(place.line)};
    fact_add(arena, digests, sha256_text(arena, buffer_text(part)), start);
}

void product_lines_digest(struct arena *arena, struct list *lines, struct list *digests)
{
    struct product_line *items = lines->items;
    struct buffer part;
    buffer_start(&part, arena);
    if (lines->count > 1) {
        qsort(items, lines->count, sizeof *items, compare_lines);
    }
    for (size_t i = 0; i < lines->count; i++) {
        add_line(&part, &items[i]);
        if (i + 1 == lines->count || compare_parts(&items[i], &items[i + 1]) != 0) {
            add_digest(arena, digests, &part, items[i].place);
            buffer_start(&part, arena);
        }
    }
}
