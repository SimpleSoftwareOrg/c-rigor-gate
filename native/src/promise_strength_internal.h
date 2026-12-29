#ifndef RIGOR_PROMISE_STRENGTH_INTERNAL_H
#define RIGOR_PROMISE_STRENGTH_INTERNAL_H

#include "promise_strength.h"
#include "mutants_verdict.h"

enum { STRENGTH_WITNESS = 1, STRENGTH_STUB = 2, STRENGTH_OTHER = 4, STRENGTH_ALL = 7 };

struct strength_target {
    struct text label;
    struct text module;
    struct text path;
    struct text test_key;
    struct text suite;
    size_t module_index;
};

struct strength_case {
    struct text target;
    struct text module;
    struct text promise;
    struct text function;
    struct text suite;
    struct text test_key;
    struct text test_id;
    size_t module_index;
    unsigned checked;
    bool has_no_result;
};

struct strength_module {
    struct text label;
    const struct mutant_report *report;
    size_t report_index;
    struct module_run run;
};

struct strength_verdict {
    bool killed;
    bool skipped;
    enum verdict_kind kind;
};

struct strength_state {
    const struct promise_strength_input *input;
    struct strength_module *modules;
    size_t module_count;
    struct strength_target *targets;
    size_t target_count;
    struct strength_case *cases;
    size_t case_capacity;
    size_t case_count;
    struct outcome_patterns patterns;
    struct approval_stems used;
    size_t outside_count;
    struct text mode;
};

bool strength_judge_witness_mode(struct strength_state *state, const struct results_files *files, struct text mode);
bool strength_own_verdict(struct strength_state *state, const struct strength_case *entry,
                          size_t index, struct strength_verdict *verdict);
bool strength_judge_modules(struct strength_state *state);
void strength_emit_unchecked(struct strength_state *state);
bool strength_put_metadata(struct strength_state *state);

#endif
