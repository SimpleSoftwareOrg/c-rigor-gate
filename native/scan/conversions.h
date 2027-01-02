#ifndef RIGOR_SCAN_CONVERSIONS_H
#define RIGOR_SCAN_CONVERSIONS_H

#include "c_types.h"
#include "fact_rows.h"
#include "function_keys.h"
#include "named_numbers.h"

struct unit_scan {
    struct work work;
    struct unit_files *files;
    struct text label;
    struct ast ast;
    struct function_keys keys;
    struct c_types types;
    struct id_map lasting;
    struct id_map written;
    struct id_map field_places;
    struct id_map own_records;
    struct id_map function_records;
    struct named_numbers numbers;
    struct json_value *record_views;
};

struct conversions {
    struct unit_scan *scan;
    struct fact_rows types;
    struct fact_rows pointer_casts;
    struct fact_rows integer_casts;
    struct fact_rows unions;
};

struct value_cut {
    const struct node *mask;
    const struct node *value;
    struct text target;
};

void conversions_open(struct conversions *conversions, struct unit_scan *scan);
void conversions_note(struct conversions *conversions, struct node *node);
void conversions_note_cut(struct conversions *conversions, const struct value_cut *cut);
void conversions_put(const struct conversions *conversions, struct json_value *object);

#endif
