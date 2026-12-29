#ifndef RIGOR_PROMISE_FILES_H
#define RIGOR_PROMISE_FILES_H

#include "git_objects.h"
#include "grading.h"
#include "result.h"

struct promise_record {
    const struct grading *grading;
    const struct git *git;
    const struct git_entries *head;
    struct gate_result *notes;
};

enum promise_base_state { PROMISE_BASE_OK, PROMISE_BASE_MISSING, PROMISE_BASE_CHANGED };

struct promise_base_check {
    struct text merge_base;
    struct text head;
    struct text path;
    struct text source;
    enum promise_base_state state;
};

bool promise_files_record(const struct promise_record *record, struct json_value **promises);
bool promise_files_base_source(const struct git *git, struct promise_base_check *check);
bool promise_files_check_witness(const struct grading *grading, struct text path);

#endif
