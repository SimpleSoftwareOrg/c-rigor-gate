#ifndef RIGOR_SCAN_PRODUCT_FUNCTIONS_H
#define RIGOR_SCAN_PRODUCT_FUNCTIONS_H

#include "conversions.h"
#include "text_set.h"

bool is_written_by_gate(const struct node *node);
bool is_written_by_product(struct unit_files *files, const struct text_set *glue, const struct node *function);
bool function_result(struct text function, struct text *result);

#endif
