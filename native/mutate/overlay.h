#ifndef RIGOR_MUTATE_OVERLAY_H
#define RIGOR_MUTATE_OVERLAY_H

#include "json.h"
#include "work.h"

bool overlay_write(struct work work, const char *path, const struct json_value *names, const char *contents);

#endif
