#ifndef RIGOR_SCAN_BIT_WORK_H
#define RIGOR_SCAN_BIT_WORK_H

#include "value_bounds.h"

bool is_bit_work(struct bounds *bounds, const struct node *value);
bool is_rest_read(struct bounds *bounds, const struct node *value);

#endif
