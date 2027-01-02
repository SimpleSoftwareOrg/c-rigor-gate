/* What C leaves undefined about pointers and the prover computes all the same: a call through a null pointer, the distance of two
 * pointers that is no whole number of elements, a place beside its object, a copy of a struct onto a part of itself
 * (docs/promise.md, "One text, one program"). In the text for the prover each of them gets a form that the prover checks. */
#ifndef PROMISE_OPEN_PLACES_H
#define PROMISE_OPEN_PLACES_H

#include <stdbool.h>
#include <stdint.h>

/* Marks what one node of an expression does with pointers. */
bool open_places_mark(uint32_t node, const char **error);

/* `left = middle = right` with structs: no check reaches the second copy. */
bool open_places_chain(uint32_t assignment);

#endif
