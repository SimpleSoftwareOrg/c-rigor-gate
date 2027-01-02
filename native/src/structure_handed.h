#ifndef RIGOR_STRUCTURE_HANDED_H
#define RIGOR_STRUCTURE_HANDED_H

#include "structure_model.h"

struct structure_handed {
    struct structure_taken *taken;
    size_t taken_count;
    bool *outside;
    size_t *outside_nodes;
    size_t outside_count;
};

void structure_handed_collect(struct structure_model *model, struct structure_handed *handed);
const struct structure_call *structure_outside_call(const struct structure_model *model, size_t node);

#endif
