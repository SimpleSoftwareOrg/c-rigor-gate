#ifndef RIGOR_PROMISE_SOURCES_H
#define RIGOR_PROMISE_SOURCES_H

#include "git_objects.h"
#include "grading.h"
#include "json.h"
#include "promise_buck.h"

bool promise_target_sources(const struct grading *grading, const struct git_entries *head,
                            const struct json_value *item, struct promise_target *target);

#endif
