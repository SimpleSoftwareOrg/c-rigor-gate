#ifndef RIGOR_SCAN_CALLEE_SOURCE_H
#define RIGOR_SCAN_CALLEE_SOURCE_H

#include "conversions.h"

void lasting_open(struct unit_scan *scan);
bool is_constant_place(const struct unit_scan *scan, const struct node *node);
struct json_value *callee_source(struct unit_scan *scan, struct node *callee);
struct json_value *callback_slots(struct unit_scan *scan);

#endif
