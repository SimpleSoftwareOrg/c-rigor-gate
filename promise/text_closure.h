/* The text that a function of a promise stands for: its own definition and, for every name in it, the definition in the same text, and so on.
 * Two equal digests mean that `run` or `draw` still does the same (docs/promise.md, "A weaker promise"). */
#ifndef PROMISE_TEXT_CLOSURE_H
#define PROMISE_TEXT_CLOSURE_H

#include "limits.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t unit;
    const char *function;
    char (*skipped)[PROMISE_NAME_MAX];
    uint32_t skipped_count;
} text_closure_t;

/* `skipped`: the promised functions. Their bodies, `requires`, `ensures` and the two structs are judged by their meaning elsewhere. */
bool text_closure_digest(const text_closure_t *closure, char digest[65], const char **error);

#endif
