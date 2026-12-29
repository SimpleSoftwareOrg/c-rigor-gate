#ifndef RIGOR_VERDICT_BOUNDS_H
#define RIGOR_VERDICT_BOUNDS_H

#include "json.h"

void verdict_bounds_recheck(struct arena *arena, const struct json_value *core, const struct json_value *assumptions,
                            struct json_value *problems);

#endif
