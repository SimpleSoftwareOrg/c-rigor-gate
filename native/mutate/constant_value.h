#ifndef RIGOR_CONSTANT_VALUE_H
#define RIGOR_CONSTANT_VALUE_H

#include "ast.h"

struct constant {
    bool known;
    bool negative;
    unsigned long long magnitude;
};

struct constant constant_read(struct text digits);
struct constant constant_beside(struct constant value, int distance);
struct constant constant_of(const struct ast_node *node, const struct constant *operands);
void constant_write(struct buffer *out, struct constant value);

#endif
