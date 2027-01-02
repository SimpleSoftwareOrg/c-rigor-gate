#ifndef RIGOR_STRUCTURE_AROUND_H
#define RIGOR_STRUCTURE_AROUND_H

#include "structure_model.h"

struct structure_around;

struct structure_around *structure_around_build(struct structure_model *model);
void structure_around_finding(struct structure_around *around, const struct structure_bfs *direct, const struct structure_taken *taken);

#endif
