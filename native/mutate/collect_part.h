#ifndef RIGOR_MUTATE_COLLECT_PART_H
#define RIGOR_MUTATE_COLLECT_PART_H

#include "json.h"
#include "work.h"

bool collect_part_valid(const struct json_value *part);
struct json_value *collect_part_ids(struct arena *arena, const struct json_value *list);
bool collect_part_ran(const struct json_value *ran, const struct json_value *mutant);
bool collect_part(struct work work, const struct json_value *manifest, struct json_value *report);

#endif
