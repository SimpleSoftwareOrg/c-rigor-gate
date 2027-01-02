#ifndef RIGOR_PROMISE_CALLERS_PLAN_H
#define RIGOR_PROMISE_CALLERS_PLAN_H

#include "judge.h"
#include "text_set.h"

struct promise_callers_module {
    struct text label;
    struct text_set files;
    struct text_set promises;
    const struct json_value *sources;
    bool has_result;
    struct text result;
    struct text reason;
    struct text unread;
};

struct promise_callers_export {
    struct text target;
    struct text_set promises;
    struct text_set names;
    bool has_names;
};

struct promise_callers_plan {
    struct promise_callers_module *modules;
    size_t count;
    struct promise_callers_export *exports;
    size_t export_count;
};

bool promise_callers_plan_load(struct judge_context *context, const struct json_value *document,
                               struct promise_callers_plan *plan);

#endif
