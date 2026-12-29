#ifndef RIGOR_SCAN_SETTLED_VALUE_H
#define RIGOR_SCAN_SETTLED_VALUE_H

#include "ast_node.h"

const struct node *written_value(const struct node *node);
const struct node *settled_value(const struct node *body, const struct node *node);

#endif
