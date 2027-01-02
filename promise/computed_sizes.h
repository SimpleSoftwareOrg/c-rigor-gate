/* The size of an array, an alignment and an enum constant are computed by the prover and by the compiler, each by itself, and the syntax tree
 * may hold only the answer of the compiler. So no value may become an enum in a size or an alignment: its sign differs (enums.h). And no
 * floating number may stand in any of them, because the lists of allowed_list.h see only the tree. For the same reason each floating number
 * of a text needs a place in the tree, wherever it stands, and so does each struct, union and enum with its parts. */
#ifndef PROMISE_COMPUTED_SIZES_H
#define PROMISE_COMPUTED_SIZES_H

#include "refusal.h"

#include <stdbool.h>
#include <stdint.h>

typedef void (*computed_sizes_report_t)(uint32_t unit, uint32_t offset, promise_refusal_kind_t kind, const char *word);

/* Reports the casts to an enum inside `[...]` and `_Alignas(...)`, and the floating numbers there, in the list of an enum and without a place in
 * the tree: the first one, when nobody asked for all (refusal.h). Only the text of a product counts, with what a macro of a system header
 * became there. */
bool computed_sizes_check(computed_sizes_report_t report, const char **error);

#endif
