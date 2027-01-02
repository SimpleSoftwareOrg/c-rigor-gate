#ifndef RIGOR_SCAN_RECORD_VIEWS_H
#define RIGOR_SCAN_RECORD_VIEWS_H

#include "conversions.h"

struct json_value *record_view_facts(struct unit_scan *scan);
struct json_value *kept_records(struct unit_scan *scan, const struct node *reference);

#endif
