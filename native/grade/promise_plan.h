#ifndef RIGOR_PROMISE_PLAN_H
#define RIGOR_PROMISE_PLAN_H

#include "grading.h"
#include "json.h"

struct grade;

struct promise_plan_result {
    struct json_value *files;
    struct json_value *document;
    struct text sha256;
    bool has_files;
};

bool promise_plan_build(struct grade *grade, struct promise_plan_result *result);

#endif
