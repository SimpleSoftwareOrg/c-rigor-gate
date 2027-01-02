#ifndef RIGOR_MUTATE_STORED_VALUES_H
#define RIGOR_MUTATE_STORED_VALUES_H

#include "generator.h"

void stored_values_of(struct generator *generator, const struct scope *scope, struct ast_node *node, size_t mark);

#endif
