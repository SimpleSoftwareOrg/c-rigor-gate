#ifndef RIGOR_SCAN_INTEGER_SHAPES_H
#define RIGOR_SCAN_INTEGER_SHAPES_H

#include "c_types.h"

struct integer_shape {
    const char *spelling;
    unsigned bits;
    bool is_signed;
};

const struct integer_shape *integer_shape_of(struct c_types *types, struct text type);
unsigned long long integer_shape_most(const struct integer_shape *shape);

#endif
