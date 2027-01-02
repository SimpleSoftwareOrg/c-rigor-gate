/* One memory, one type (docs/promise.md, "One text, one program").
 * The prover and the compiler give a pointer different bytes, take a bool with another byte than 0 or 1 in different ways, and keep a
 * const object in different ways. So memory that holds a pointer or a bool may only be used with the type it was written with. */
#ifndef PROMISE_VIEWS_H
#define PROMISE_VIEWS_H

#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*views_report_t)(uint32_t node, promise_refusal_kind_t kind, const char *name);

void views_reset(void);

/* Checks the nodes `[first, end)` of one function or variable. `marks`: the text for the prover may get checks of its own. */
bool views_check(uint32_t first, uint32_t end, bool marks, views_report_t report, const char **error);

/* After the last function: what went through `void *` as one type must not come back as another. */
bool views_finish(bool marks, views_report_t report, const char **error);

#endif
