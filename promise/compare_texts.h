/* What a comparison of two promises needs to know beside `requires` and `ensures` (docs/promise.md, "A weaker promise"):
 * whether both texts mean the same for the prover and the compiler, and whether `run` and `draw` are still the same. */
#ifndef PROMISE_COMPARE_TEXTS_H
#define PROMISE_COMPARE_TEXTS_H

#include "compare.h"
#include "limits.h"
#include "text_closure.h"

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
    bool newer;
} compare_side_t;

typedef struct {
    text_meaning_t run;
    text_meaning_t draw;
    text_meaning_t requires;
    text_meaning_t ensures;
} compare_digests_t;

/* Forgets what the sides of an earlier comparison use. */
void compare_texts_reset(void);

/* Reads one side, changes its text for the prover (text_patch.h) and finds the digest of each part of a promise.
 * A place that the prover may read in another way than the compiler is in promise_refusal(). */
bool compare_texts_read(const compare_opts_t *opts, compare_side_t *side, compare_digests_t *digests, const char **error);

/* Another `run` or `draw` counts as weaker: what was promised before is no longer checked in the same way. */
void compare_texts_judge(const compare_digests_t *before, const compare_digests_t *after, compare_entry_t *entry);

/* `requires` and `ensures` read a value that C leaves open, and say the same on both sides, down to the last declaration. The prover takes such
 * a value twice, once for each side, so only here the words decide and not the prover. */
bool compare_texts_same(const compare_digests_t *before, const compare_digests_t *after);

/* The functions that the changed texts of both sides call, or an empty text. */
const char *compare_texts_model(size_t *length);

/* The reason for `undecided` when a side holds such a place, or NULL. A promise that is new has only the newer side. */
const char *compare_texts_unclear(bool newer_only);

/* `requires` or `ensures` needs a body that is not in the file of the promise: the prover has nothing to compare. */
bool compare_texts_outside(void);

#endif
