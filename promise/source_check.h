#ifndef PROMISE_SOURCE_CHECK_H
#define PROMISE_SOURCE_CHECK_H

#include "sources.h"

#include <stdbool.h>
#include <stddef.h>

bool promise_sources_check(const char *promise_text, size_t promise_length, const char **error);

#endif
