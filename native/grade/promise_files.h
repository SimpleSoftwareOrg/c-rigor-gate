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

bool promise_files_record(const struct promise_record *record, struct json_value **promises);
bool promise_files_check_witness(const struct grading *grading, struct text path);

#endif
