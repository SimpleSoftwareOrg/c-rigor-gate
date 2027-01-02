/* What each function reads and changes, and what one expression does (docs/promise.md, "One text, one program"). */
#ifndef PROMISE_FLOW_H
#define PROMISE_FLOW_H

#include "effects.h"

#include <stdbool.h>
#include <stdint.h>

/* The two parts of an expression at `node` meet, or `unknown`: a form of C that is not understood. */
typedef void (*flow_report_t)(uint32_t node, bool unknown);

bool flow_collect(const char **error);

/* `report` may be NULL. */
void flow_effects(uint32_t node, effects_t *out, flow_report_t report);

/* The name that a call calls, or TREE_NONE when the function comes from an expression. */
uint32_t flow_callee_name(uint32_t call);

/* The declaration of the function that a call names, or TREE_NONE when a pointer leads to it. */
uint32_t flow_callee(uint32_t call);

/* The body-bearing declaration of a named function, or TREE_NONE. */
uint32_t flow_definition(uint32_t declaration);

#endif
