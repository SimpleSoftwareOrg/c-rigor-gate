#ifndef RIGOR_SCAN_PREMISES_H
#define RIGOR_SCAN_PREMISES_H

#include "integer_shapes.h"
#include "named_numbers.h"

struct trail {
    const struct node *node;
    size_t index;
    const struct trail *upper;
};

struct premise {
    const struct node *small;
    const struct node *large;
    bool strict;
};

struct truth {
    const struct node *condition;
    bool holds;
    bool apart;
};

bool is_same_value(struct c_types *types, const struct node *left, const struct node *right);
const struct node *bare_value(struct c_types *types, const struct node *node);
void premises_of_condition(struct arena *arena, struct truth truth, struct list *premises);
void premises_of_place(struct c_types *types, const struct trail *place, struct list *premises);
void differences_of_place(struct c_types *types, const struct trail *place, struct list *premises);

#endif
