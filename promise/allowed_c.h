/* The C that the prover and the compiler read alike (docs/promise.md, "The C that a proof may hold"): kinds of syntax, operators,
 * conversions, types and attributes, each with the places where it may stand. Everything else is refused, also what a newer clang adds. */
#ifndef PROMISE_ALLOWED_C_H
#define PROMISE_ALLOWED_C_H

#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*allowed_report_t)(uint32_t node, promise_refusal_kind_t kind, const char *name);

/* Finds the objects and the declarations outside of every function that hold something else. */
bool allowed_c_collect(const char **error);

/* The nodes of one function, and the objects and functions that it names. `here`: what they hold is said about the place that names them. */
void allowed_c_check(uint32_t function, bool here, allowed_report_t report);

#endif
