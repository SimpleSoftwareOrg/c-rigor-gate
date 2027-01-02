#ifndef RIGOR_SCAN_RECORD_FUNCTIONS_H
#define RIGOR_SCAN_RECORD_FUNCTIONS_H

#include "conversions.h"

bool record_may_hold_functions(struct unit_scan *scan, unsigned record);
struct json_value *records_held(struct unit_scan *scan);

#endif
