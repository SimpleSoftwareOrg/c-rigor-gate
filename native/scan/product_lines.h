#ifndef RIGOR_SCAN_PRODUCT_LINES_H
#define RIGOR_SCAN_PRODUCT_LINES_H

#include "fact_list.h"

void product_lines_add(struct arena *arena, struct list *lines, struct text line, const struct place *place);
void product_lines_digest(struct arena *arena, struct list *lines, struct list *digests);

#endif
