/* Constants that the prover and the compiler work out, each by itself: an enum constant, a case label, an alignment, the size of an array and the
 * index before the value of an element. The prover has to come to the number of the compiler: another one is an error there, so no answer
 * (docs/promise.md, "One text, one program"). The tree of the compiler has the number for the first three, and for the others the compiler is
 * asked (compiler_numbers.h). A plain number and the name of an enum constant are left as they are. */
#ifndef PROMISE_CONSTANT_VALUES_H
#define PROMISE_CONSTANT_VALUES_H

#include "cbmc.h"
#include "computed_sizes.h"

#include <stdbool.h>

/* Finds them in the text of the products and gives the prover the numbers. Comes before every other change of the text, so that the others
 * stand inside. */
bool constant_values_mark(const promise_opts_t *opts, const char **error);

/* Reports the places without a number. */
void constant_values_check(computed_sizes_report_t report);

#endif
