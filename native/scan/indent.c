#include "indent.h"

#include <string.h>

static const char blank[] = "                                ";

enum { WIDE = sizeof blank - 1, NARROW = 8, SINGLE = 1 };

static const char *skip_blanks(const char *cursor, const char *end, size_t width)
{
    while ((size_t)(end - cursor) >= width && memcmp(cursor, blank, width) == 0) {
        cursor += width;
    }
    return cursor;
}

static const char *skip_spaces(const char *cursor, const char *end)
{
    const char *rest = skip_blanks(cursor, end, WIDE);
    return skip_blanks(skip_blanks(rest, end, NARROW), end, SINGLE);
}

size_t indent_drop(struct indent *indent, char *bytes, size_t length)
{
    const char *end = bytes + length;
    const char *cursor = indent->is_open ? skip_spaces(bytes, end) : bytes;
    char *kept = bytes;
    while (cursor < end) {
        const char *line_break = memchr(cursor, '\n', (size_t)(end - cursor));
        const char *stop = line_break == NULL ? end : line_break + 1;
        size_t count = (size_t)(stop - cursor);
        memmove(kept, cursor, count);
        kept += count;
        indent->is_open = line_break != NULL;
        cursor = indent->is_open ? skip_spaces(stop, end) : end;
    }
    return (size_t)(kept - bytes);
}
