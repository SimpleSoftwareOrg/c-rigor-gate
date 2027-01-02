/* The lists themselves: what is not on them is refused. */
#ifndef PROMISE_ALLOWED_LIST_H
#define PROMISE_ALLOWED_LIST_H

#include "tree.h"

#include <stdbool.h>
#include <stdint.h>

/* Where an expression stands. ALONE: a statement of its own. HEAD: the first or the third part of a `for`. WHOLE: it starts an object, is
 * assigned, handed on or given back. PART: everything else, so something is done with its value. */
enum { PLACE_ALONE = 1U, PLACE_HEAD = 2U, PLACE_WHOLE = 4U, PLACE_PART = 8U, PLACE_ALL = 15U };

/* The places where a kind of node may stand, and 0 for a kind that is not on the list. */
uint32_t allowed_kind(const char *word);

/* The same for an operator; `two` is false for an operator with one operand. */
uint32_t allowed_operator(const char *word, bool two);

bool allowed_conversion(const char *word);

bool allowed_attribute(const char *word);

/* A type without a struct, a union or an enum. */
bool allowed_plain_type(const char *word);

/* `sizeof` and its like. */
bool allowed_question(const char *word);

#endif
