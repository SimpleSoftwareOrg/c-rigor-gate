/* The size and the alignment of a struct or a union and the place of each member are worked out by the prover and by the compiler, each by
 * itself. So the compiler is asked for its numbers (compiler_numbers.h), and the text of the prover gets them as a `_Static_assert`: another
 * number is an error there, so no answer. This counts for the structs of a product; those of a system header are not asked for. */
#ifndef PROMISE_RECORD_LAYOUTS_H
#define PROMISE_RECORD_LAYOUTS_H

#include "cbmc.h"
#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*record_layouts_report_t)(uint32_t node, promise_refusal_kind_t kind, const char *name);

bool record_layouts_mark(const promise_opts_t *opts, const char **error);

/* Reports the structs that no text can name again, so nobody could ask. */
void record_layouts_check(record_layouts_report_t report);

#endif
