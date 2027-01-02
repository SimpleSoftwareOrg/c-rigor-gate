/* The size of an array and an alignment are computed by the prover and by the compiler, each by itself, and the syntax tree holds only the
 * answer of the compiler. So no value may become an enum there: its sign differs (enums.h). */
#ifndef PROMISE_COMPUTED_SIZES_H
#define PROMISE_COMPUTED_SIZES_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*computed_sizes_report_t)(uint32_t unit, uint32_t offset, bool known);

/* Reports the casts to an enum (the first, when nobody asked for all: refusal.h) inside `[...]` and `_Alignas(...)` in the text of a product. */
bool computed_sizes_check(computed_sizes_report_t report, const char **error);

#endif
