/* A header may hold pragmas such as `#pragma pack(2)`, and a pragma works on all text after it, also on the text of a product. So a header
 * with a pragma counts as a header only as a whole, and only when nothing of its pragmas is left at its end. */
#ifndef PROMISE_HEADER_PRAGMAS_H
#define PROMISE_HEADER_PRAGMAS_H

#include <stdbool.h>
#include <stddef.h>

/* The text that one marker enters: `end` is the place of the marker that leaves it, or the end of the text. */
typedef struct {
    size_t begin;
    size_t end;
    bool directives;
} header_region_t;

/* `marker` is the place of a marker that enters a file. `directives`: the file itself holds a directive, not only a file inside it. */
header_region_t header_region(const char *text, size_t length, size_t marker);

/* After the text every pragma is as it was before. */
bool header_pragmas_balanced(const char *text, size_t length);

#endif
