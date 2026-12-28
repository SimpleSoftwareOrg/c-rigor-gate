/* #857: the node dies with the frame, the list of the caller does not. */
#include <stddef.h>
#include <stdint.h>

struct node {
    int32_t value;
};

struct list {
    const struct node *head;
};

static void add_node(struct list *list, const struct node *node)
{
    list->head = node;
}

void kept_out(struct list *list, int32_t seed);
void kept_out(struct list *list, int32_t seed)
{
    struct node node = {seed};
    add_node(list, &node);
}
