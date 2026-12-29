#ifndef RIGOR_PROMISE_BUCK_H
#define RIGOR_PROMISE_BUCK_H

#include "git_objects.h"
#include "grading.h"

struct promise_target {
    struct text path;
    struct text target;
    bool prove;
    long long unwind;
    struct text *sources;
    size_t source_count;
};

struct promise_targets {
    struct promise_target *items;
    size_t count;
};

struct promise_base_scan {
    const struct grading *grading;
    const struct git *git;
    struct text commit;
    const struct git_entries *entries;
    struct promise_targets *out;
};

bool promise_targets_read_base(const struct promise_base_scan *scan);

#endif
