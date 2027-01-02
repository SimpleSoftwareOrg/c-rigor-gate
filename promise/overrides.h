/* `{.word = 1, .byte = 2}` for a union: the compiler keeps the last value, the prover mixes the two. `{1, 2, 3}` for a union inside a struct:
 * without the inner braces the prover puts the values into other places. The syntax tree shows neither. So the pinned compiler is asked for
 * its own warnings about both, on a text in which nothing can turn them off. */
#ifndef PROMISE_OVERRIDES_H
#define PROMISE_OVERRIDES_H

#include "cbmc.h"
#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*overrides_report_t)(uint32_t node, promise_refusal_kind_t kind, const char *name);

/* `report` gets the first such list of each file. */
bool overrides_check(const promise_opts_t *opts, overrides_report_t report, const char **error);

#endif
