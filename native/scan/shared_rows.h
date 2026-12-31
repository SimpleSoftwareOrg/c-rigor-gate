#ifndef RIGOR_SCAN_SHARED_ROWS_H
#define RIGOR_SCAN_SHARED_ROWS_H

#include "json.h"
#include "work.h"

bool share_unit_rows(struct work work, const struct json_value *units, bool house, struct json_value **shared);

#endif
