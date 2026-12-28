/* #857: a callee that only reads, a static object stored in an object of the caller, and a list and its nodes in one frame. */
#include <stddef.h>
#include <stdint.h>

struct node {
    const struct node *next;
    int32_t value;
};

struct list {
    const struct node *head;
};

static int32_t read_value(const struct node *node)
{
    return node->value;
}

static void add_node(struct list *list, struct node *node)
{
    node->next = list->head;
    list->head = node;
}

static void add_last(struct list *list, const struct node *node)
{
    list->head = node;
}

static int32_t total(const struct list *list)
{
    int32_t sum = 0;
    for (const struct node *node = list->head; node != NULL; node = node->next) {
        sum += read_value(node);
    }
    return sum;
}

void kept_static(struct list *list);
void kept_static(struct list *list)
{
    static const struct node last = {NULL, 1};
    add_last(list, &last);
}

int32_t kept_nothing(int32_t seed);
int32_t kept_nothing(int32_t seed)
{
    struct list list = {NULL};
    struct node first = {NULL, seed};
    struct node second = {NULL, seed};
    add_node(&list, &first);
    add_node(&list, &second);
    return total(&list);
}
