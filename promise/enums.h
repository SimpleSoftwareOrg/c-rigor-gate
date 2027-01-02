/* An enum that is used as a number. The compiler keeps an enum without negative constants as an unsigned int, the prover as an int: the two
 * read the same 32 bits, and give them another value as soon as the sign counts (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_ENUMS_H
#define PROMISE_ENUMS_H

#include <stdbool.h>
#include <stdint.h>

/* The expression at `node` uses the sign of an enum: it becomes wider, it is ordered, divided, shifted, or moves a pointer. */
bool enum_as_number(uint32_t node);

/* The type of the node or of one of its parts is none that the gate knows, such as a complex number. */
bool enum_unknown(uint32_t node);

#endif
