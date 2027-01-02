/* What a comparison of two promises needs to know beside `requires` and `ensures` (docs/promise.md, "A weaker promise"):
 * whether both texts mean the same for the prover and the compiler, and whether `run` and `draw` are still the same. */
#ifndef PROMISE_COMPARE_TEXTS_H
#define PROMISE_COMPARE_TEXTS_H

#include "compare.h"
#include "limits.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *path;
    char *text;
    size_t length;
    size_t capacity;
    char (*names)[PROMISE_NAME_MAX];
    uint32_t count;
} compare_side_t;

typedef struct {
    char run[65];
    char draw[65];
} compare_digests_t;

/* Reads one side, gives its struct literals a temporary object (literal_patch.h) and finds the digest of each `run` and `draw`.
 * A place that the prover may read in another way than the compiler is in promise_refusal(). */
bool compare_texts_read(const compare_opts_t *opts, compare_side_t *side, compare_digests_t *digests, const char **error);

/* Another `run` or `draw` counts as weaker: what was promised before is no longer checked in the same way. */
void compare_texts_judge(const compare_digests_t *before, const compare_digests_t *after, compare_entry_t *entry);

/* The reason for `undecided` when a side holds such a place, or NULL. */
const char *compare_texts_unclear(void);

#endif
