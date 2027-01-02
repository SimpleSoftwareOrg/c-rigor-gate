/* The functions of the C library that a proof may use (docs/promise.md, "One text, one program").
 * Each entry was compared with the machine: selftest/promise/library holds the values. A function that is not here is refused. */
#ifndef PROMISE_LIBRARY_RULES_H
#define PROMISE_LIBRARY_RULES_H

#include <stdbool.h>

typedef enum {
    LIBRARY_UNKNOWN = 0,
    LIBRARY_VALUE,
    LIBRARY_SIGN,
    LIBRARY_NUMBER,
    LIBRARY_COPY,
    LIBRARY_FILL,
    LIBRARY_BYTES,
    LIBRARY_PLACE
} library_kind_t;

library_kind_t library_kind(const char *name);

#endif
