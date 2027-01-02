/* The names and the files that the runner adds to a text by itself. A product or a promise that has one of them could answer for the runner, so
 * such a text gets no verdict. What the runner reads back it takes by its place as well, never by the name alone. */
#ifndef PROMISE_RUNNER_NAMES_H
#define PROMISE_RUNNER_NAMES_H

#include <stdbool.h>
#include <stddef.h>

/* Looks at the text as it was written, before the runner adds anything. */
bool runner_names_free(const char *text, size_t length, const char *shown_path, const char **error);

#endif
