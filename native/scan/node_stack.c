#include "node_stack.h"

void node_push(struct arena *arena, struct list *stack, struct node *node)
{
    if (node != NULL) {
        struct node **slot = list_add(arena, stack, sizeof *slot);
        *slot = node;
    }
}

struct node *node_pop(struct list *stack)
{
    struct node *const *nodes = stack->items;
    return nodes[--stack->count];
}

void node_push_children(struct arena *arena, struct list *stack, const struct node *node)
{
    for (size_t i = node->inner_count; i > 0; i--) {
        node_push(arena, stack, node->inner[i - 1]);
    }
}
