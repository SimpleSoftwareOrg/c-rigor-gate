/* The text that a function of a promise stands for: its own definition and, for every name in it, each declaration of that name in the same
 * preprocessed text, and so on, whether it comes from the product or from a header. Two equal digests mean that the function still says the
 * same: the same words, types, members, attributes, alignments, pragmas and prototypes (docs/promise.md, "A weaker promise"). */
#ifndef PROMISE_TEXT_CLOSURE_H
#define PROMISE_TEXT_CLOSURE_H

#include "limits.h"

#include <stdbool.h>
#include <stdint.h>

/* `skipped`: the promised functions. Their own declarations are no part of `run` or `draw`. `judged`: the function whose structs `given` and
 * `got` are compared member by member somewhere else, or NULL. Their words do not count then, unless a bracket stands in them or in a type
 * behind them: that comparison sees no alignment, no attribute and no type of a function. */
typedef struct {
    const char *function;
    char (*skipped)[PROMISE_NAME_MAX];
    uint32_t skipped_count;
    const char *judged;
} text_closure_t;

/* `open`: the function may read a value that the prover leaves open: static data that may change, or a place that got another text for the
 * prover (text_patch.h). */
typedef struct {
    char digest[65];
    bool open;
} text_meaning_t;

/* Reads the words and the declarations of a unit of tree.h. */
bool text_closure_begin(uint32_t unit, const char **error);

bool text_closure_read(const text_closure_t *closure, text_meaning_t *meaning, const char **error);

#endif
