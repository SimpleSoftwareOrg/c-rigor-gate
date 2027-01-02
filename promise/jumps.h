/* A jump into the scope of a variable that does not pass its declaration (docs/promise.md, "One text, one program").
 * The variable exists then, and nothing gave it a value: the compiler sets a variable without a first value to zero at its declaration. It may
 * take another value at each use, and the prover takes one. */
#ifndef PROMISE_JUMPS_H
#define PROMISE_JUMPS_H

#include <stdbool.h>
#include <stdint.h>

/* The node is a `goto`, a `case` or a `default` whose way leads past a declaration into its scope. */
bool jumps_past(uint32_t node);

#endif
