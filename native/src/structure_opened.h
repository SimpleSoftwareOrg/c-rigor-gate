#ifndef RIGOR_STRUCTURE_OPENED_H
#define RIGOR_STRUCTURE_OPENED_H

#include "structure_model.h"
#include "text_set.h"

struct structure_opened {
    struct text_set records;
    struct text_set functions;
    bool all;
};

void structure_opened_collect(const struct structure_model *model, struct structure_opened *opened);
bool structure_site_opened(const struct structure_opened *opened, const struct structure_site *site);

#endif
