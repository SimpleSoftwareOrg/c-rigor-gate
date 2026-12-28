#ifndef RIGOR_PROMISE_TARGETS_H
#define RIGOR_PROMISE_TARGETS_H

#include "facts.h"
#include "failure.h"
#include "json.h"
#include "text_set.h"

enum promise_target_problem_kind { PROMISE_FILE_WITHOUT_TARGET, PROMISE_TARGET_WITHOUT_FUNCTION, PROMISE_MODULE_NOT_FOUND };

struct promise_target_problem {
    enum promise_target_problem_kind kind;
    struct text path;
    struct text target;
    struct text module;
};

struct promise_target_selection {
    struct text_set targets;
    struct text_set modules;
    struct promise_target_problem *problems;
    size_t problem_count;
};

struct promise_targets_input {
    struct arena *arena;
    const struct json_value *promises;
    const struct facts_set *facts;
    struct failure *failure;
};

bool promise_targets_select(const struct promise_targets_input *input, struct promise_target_selection *selection);

#endif
