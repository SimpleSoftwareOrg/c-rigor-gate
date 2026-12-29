#ifndef RIGOR_SCAN_HANDED_TYPES_H
#define RIGOR_SCAN_HANDED_TYPES_H

#include "conversions.h"

struct handed_types {
    struct list functions;
    bool untold;
};

void handed_types_note(struct unit_scan *scan, struct node *call, const struct node *function, struct handed_types *handed);
struct json_value *handed_types_json(struct unit_scan *scan, const struct handed_types *handed);

#endif
