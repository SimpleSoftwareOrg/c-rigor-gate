#ifndef PROMISE_SOURCE_GUARD_H
#define PROMISE_SOURCE_GUARD_H

#include <stdbool.h>
#include <stddef.h>

bool promise_source_guard_check(const char *text, size_t length, const char *shown_path, const char **error);

#endif
