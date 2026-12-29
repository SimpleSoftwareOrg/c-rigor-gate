#ifndef PROMISE_SOURCE_WORDS_H
#define PROMISE_SOURCE_WORDS_H

#include <stdbool.h>
#include <stddef.h>

const char *promise_weak_kind(const char *name, size_t length);

bool promise_bad_builtin(const char *name, size_t length);

bool promise_bad_reserved(const char *name, size_t length);

bool promise_attribute_allowed(const char *name, size_t length);

bool promise_pragma_allowed(const char *text, size_t length);

#endif
