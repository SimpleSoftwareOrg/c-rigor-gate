#ifndef PROMISE_SOURCE_GUARD_H
#define PROMISE_SOURCE_GUARD_H

#include "source_binding.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*promise_guard_visit_fn)(void *ctx, size_t offset, uint32_t line, const char *file);

bool promise_source_guard_check(const char *text, size_t length, const char *shown_path, const char **error);

/* Gives every refused construct to `visit` and goes on. A construct that can bind one of `names`, or that cannot be read with certainty, is an
 * error, in the headers of the tools too; their other constructs are not given to `visit`. */
bool promise_source_guard_collect(const char *text, size_t length, const char *shown_path, const binding_names_t *names,
                                  promise_guard_visit_fn visit, void *ctx, const char **error);

#endif
