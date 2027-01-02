/* Finds the places where the prover and the compiler may read one text as two programs, in the syntax trees of the promise and of its
 * sources: the order of evaluation, a struct that is built from its own members, an enum used as a number, and a promised function whose body
 * is not in a source (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_AGREE_TREE_H
#define PROMISE_AGREE_TREE_H

#include "cbmc.h"
#include "limits.h"
#include "tree.h"

#include <stdbool.h>
#include <stdint.h>

/* Unit 0 is the promise. Without `whole` only `requires` and `ensures` are followed: that is all a comparison of two promises uses. */
typedef struct {
    const tree_input_t *units;
    uint32_t unit_count;
    char (*names)[PROMISE_NAME_MAX];
    uint32_t name_count;
    bool whole;
} promise_agree_input_t;

/* Returns false with *error when no answer is possible. What it finds is in promise_refusal(); the literals that need a temporary
 * object are in text_patch.h. */
bool promise_agree_tree(const promise_opts_t *opts, const promise_agree_input_t *input, const char **error);

/* The same checks for every function of the product, for the check of callers: the first `promise_units` units are promises. Every refusal
 * goes to the visitor of refusal.h. The trees stay loaded. */
bool promise_agree_functions(const promise_opts_t *opts, const promise_agree_input_t *input, uint32_t promise_units, const char **error);

/* The promise of a proof with its registered sources. */
bool promise_agree_proof(const promise_opts_t *opts, char names[][PROMISE_NAME_MAX], uint32_t count, const char **error);

/* The prover brings a body of its own for `name`, and the table of library_rules.h does not hold it. */
void promise_agree_refuse_library(const char *name);

#endif
