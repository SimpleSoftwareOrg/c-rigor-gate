/* Three ways in which the prover reads a union as another one than the compiler:
 * - a union whose largest member does not fill it: the prover gives the bytes at its end a type of their own, and that type a stricter
 *   alignment, so each struct around the union gets another size;
 * - a union with one member that has parts: a list of values may leave out the inner braces without a warning of the compiler, and the
 *   prover then puts the values into other places;
 * - `static const union { uint8_t byte; uint32_t word; } first = {1U}` and then `first.word`: the bytes behind the first member have no value
 *   in C, and the compiler may take any. The prover takes them as zero in an object that it holds fixed, and leaves them open everywhere else. */
#ifndef PROMISE_UNIONS_H
#define PROMISE_UNIONS_H

#include "views.h"

#include <stdbool.h>
#include <stdint.h>

void unions_reset(void);

/* Looks at each union of all units. */
void unions_check_types(views_report_t report);

/* Notes the first value of one variable that lasts for the whole program. */
void unions_check_start(uint32_t variable);

/* Reports a noted value when the same union is used with a member that is larger. Returns false with *error when a table is full. */
bool unions_finish(views_report_t report, const char **error);

#endif
