#ifndef RIGOR_MUTATE_PLACEHOLDER_H
#define RIGOR_MUTATE_PLACEHOLDER_H

#include "ast.h"

bool is_placeholder(const struct ast_node *body, const struct ast_node *declaration, const struct ast_node *value);

#endif
