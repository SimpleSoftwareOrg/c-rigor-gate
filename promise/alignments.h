/* `_Alignas(double)` is `_Alignas(_Alignof(double))` in C. The prover leaves out the first form and reads the second one, so the text for
 * the prover gets the second one at every place where an alignment may stand (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_ALIGNMENTS_H
#define PROMISE_ALIGNMENTS_H

#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*alignments_report_t)(uint32_t node, promise_refusal_kind_t kind, const char *name);

/* `report` gets a declaration with two alignments. */
bool alignments_mark(alignments_report_t report, const char **error);

#endif
