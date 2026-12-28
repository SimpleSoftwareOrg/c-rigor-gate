#ifndef RIGOR_SCAN_UNUSED_RESULTS_H
#define RIGOR_SCAN_UNUSED_RESULTS_H

#include "conversions.h"

struct result_facts {
    struct json_value *unmarked;
    struct json_value *discarded;
};

struct result_facts unused_result_facts(struct unit_scan *scan, const struct unit_file *source, const struct list *glue);

#endif
