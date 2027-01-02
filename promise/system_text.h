/* Which text between two line markers comes from a header of the C library or of the compiler (docs/promise.md, "One text, one program").
 * A marker alone says nothing, because a product can write one. So the pinned compiler reads the same headers itself, and only words that
 * it finds there, in that header and in that order, are text of a header. Everything else is text of the product, also behind a marker. */
#ifndef PROMISE_SYSTEM_TEXT_H
#define PROMISE_SYSTEM_TEXT_H

#include "cbmc.h"
#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reads the headers that the markers of these files lead to, with the compiler. Before this call no text comes from a header. */
bool system_text_begin(const promise_opts_t *opts, const char *const *paths, uint32_t count, const char **error);

/* `text` begins after a marker for `path` and goes on to the end of the file; the next marker ends the part that is looked at. */
bool system_text_known(const char *path, const char *text, size_t length);

typedef struct {
    char path[PROMISE_PATH_MAX];
    bool enters;
    bool leaves;
    bool system;
} system_marker_t;

/* A line `# 12 "path" 1 3` begins at `pos`. */
bool system_text_marker_at(const char *text, size_t length, size_t pos);

/* False when the line from `pos` to `end` names no file. */
bool system_text_marker(const char *text, size_t end, size_t pos, system_marker_t *marker);

/* Moves `pos` over one word and the blanks before it. False at the next marker and at the end. */
bool system_text_word(const char *text, size_t length, size_t *pos, size_t *begin);

/* `marker` is the place of a marker that enters `path`. A file without a directive of its own needs no more than system_text_known. A file with
 * one has to be there from its begin to its end, and its pragmas may leave nothing behind (header_pragmas.h). */
bool system_text_whole(const char *path, const char *text, size_t length, size_t marker);

/* The end of a line; a line goes on after a backslash. */
size_t system_text_line_end(const char *text, size_t length, size_t pos);

#endif
