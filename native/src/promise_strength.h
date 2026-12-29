#ifndef RIGOR_PROMISE_STRENGTH_H
#define RIGOR_PROMISE_STRENGTH_H

#include "approvals.h"
#include "facts.h"
#include "judge.h"
#include "mutants_report.h"
#include "promise_targets.h"
#include "results.h"

struct promise_strength_input {
    struct judge_context *context;
    const struct promise_target_selection *selection;
    const struct facts_set *facts;
    const struct mutant_reports *reports;
    const struct results_files *release;
    const struct results_files *san;
    const struct approval_set *approvals;
};

bool promise_strength_decide(const struct promise_strength_input *input);
bool promise_strength_judge(struct judge_context *context);

#endif
