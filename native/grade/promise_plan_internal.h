#ifndef RIGOR_PROMISE_PLAN_INTERNAL_H
#define RIGOR_PROMISE_PLAN_INTERNAL_H

#include "grading.h"
#include "json.h"
#include "promise_buck.h"
#include "promise_plan.h"
#include "text_set.h"

enum plan_status {
    PLAN_UNCHANGED,
    PLAN_CHANGED,
    PLAN_ADDED,
    PLAN_REMOVED
};

struct maybe_blob {
    struct text value;
    bool present;
};

struct plan_source {
    struct text path;
    struct maybe_blob base;
    struct maybe_blob head;
    struct text base_text;
    struct text head_text;
    struct text_set old_names;
    struct text_set new_names;
};

struct plan_row {
    struct text path;
    bool has_base;
    bool has_head;
    struct text base_blob;
    struct text head_blob;
    struct text_set old_names;
    struct text_set new_names;
    enum plan_status status;
    bool has_old_target;
    bool has_new_target;
    struct promise_target old_target;
    struct promise_target new_target;
    bool has_old_path;
    struct text old_path;
};

struct plan_build {
    struct grade *grade;
    const struct grading *grading;
    const struct git *git;
    struct git_entries base_entries;
    struct git_entries head_entries;
    struct promise_targets old_targets;
    struct promise_targets head_targets;
    struct plan_source *sources;
    size_t source_count;
    struct plan_row *rows;
    size_t row_count;
};

bool promise_plan_write(struct plan_build *build, struct promise_plan_result *result);

#endif
