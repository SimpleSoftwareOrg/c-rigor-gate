/* Floating values that a program starts with (docs/promise.md, "One text, one program"). The compiler computes them itself, so no check can go
 * around them in the text for the prover: a result that is not finite, or that cannot be followed here, is refused. */
#ifndef PROMISE_FIXED_FLOATS_H
#define PROMISE_FIXED_FLOATS_H

#include "views.h"

/* Looks at the first value of one variable. */
void fixed_floats_check(uint32_t variable, views_report_t report);

#endif
