/* Three ways in which the prover reads a union as another one than the compiler:
 * - a union whose largest member does not fill it: the prover gives the bytes at its end a type of their own, and that type a stricter
 *   alignment, so each struct around the union gets another size;
 * - a union with one member that has parts: a list of values may leave out the inner braces without a warning of the compiler, and the
 *   prover then puts the values into other places;
 * - a list of values for a union, `{.byte = 1U}`, with a member that does not fill it: the bytes behind that member have no value in C, and the
 *   compiler may take another one at each use. The prover takes one value for all uses. */
#ifndef PROMISE_UNIONS_H
#define PROMISE_UNIONS_H

#include "views.h"

#include <stdbool.h>
#include <stdint.h>

/* Looks at each union of all units. */
void unions_check_types(views_report_t report);

/* A list of values for a union that leaves bytes behind its member, wherever the list stands. A union that a list leaves out is zero as a whole. */
bool unions_leave_tail(uint32_t node);

#endif
