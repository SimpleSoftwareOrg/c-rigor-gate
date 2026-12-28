#ifndef RIGOR_SCAN_NODE_STACK_H
#define RIGOR_SCAN_NODE_STACK_H

#include "ast_node.h"
#include "work.h"

void node_push(struct arena *arena, struct list *stack, struct node *node);
struct node *node_pop(struct list *stack);
void node_push_children(struct arena *arena, struct list *stack, const struct node *node);

#endif
