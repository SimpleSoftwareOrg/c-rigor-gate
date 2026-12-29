#ifndef RIGOR_SCAN_VALUE_BOUNDS_H
#define RIGOR_SCAN_VALUE_BOUNDS_H

#include "premises.h"

struct bound {
    bool negative;
    unsigned long long most;
};

struct bounds {
    struct c_types *types;
    const struct named_numbers *numbers;
    const struct node *body;
    struct list premises;
};

struct bound bound_of(struct bounds *bounds, const struct node *node);

#endif
