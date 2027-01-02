#ifndef RIGOR_STRUCTURE_HANDED_H
#define RIGOR_STRUCTURE_HANDED_H

#include "structure_model.h"

struct structure_passed {
    struct text lib;
    size_t node;
};

struct structure_handed {
    struct structure_taken *taken;
    size_t taken_count;
    size_t taken_room;
    struct structure_passed *passed;
    size_t passed_count;
    size_t passed_room;
};

void structure_handed_collect(struct structure_model *model, struct structure_handed *handed);

#endif
