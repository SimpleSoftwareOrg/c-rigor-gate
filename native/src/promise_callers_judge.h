#ifndef RIGOR_PROMISE_CALLERS_JUDGE_H
#define RIGOR_PROMISE_CALLERS_JUDGE_H

#include "judge.h"
#include "promise_callers_plan.h"

enum {
    PROMISE_CALLERS_MAX_REASONS = 64,
    PROMISE_CALLERS_REASON_MAX = 256
};

struct promise_callers_reason_count {
    char reason[PROMISE_CALLERS_REASON_MAX];
    size_t count;
};

struct promise_callers_counts {
    long long callers;
    long long calls;
    long long shown;
    long long not_shown;
    long long undecided;
    long long unread_modules;
    long long under_own;
    struct promise_callers_reason_count reasons[PROMISE_CALLERS_MAX_REASONS];
    size_t reason_count;
};

bool promise_callers_judge(struct judge_context *context);
struct json_value *promise_callers_result_finding(struct judge_context *context, const struct text *module,
                                                  const char *reason);
void promise_callers_result_finding_value(struct judge_context *context, const struct text *module,
                                          const char *reason, struct text value);
struct promise_callers_answer {
    const struct promise_callers_module *module;
    struct json_value *document;
    const char *problem;
};

void promise_callers_read_answer(struct judge_context *context, const char *path, struct promise_callers_answer *answer);
bool promise_callers_report_answer(struct judge_context *context, const struct promise_callers_answer *answer,
                                   struct promise_callers_counts *total);
bool promise_callers_answer_counts(const struct promise_callers_answer *answer);
void promise_callers_settle_conditions(struct arena *arena, const struct promise_callers_plan *plan,
                                       const struct promise_callers_answer *answers);
bool promise_callers_is_exported(const struct promise_callers_export *export, struct text name);
bool promise_callers_report_exports(struct judge_context *context, const struct promise_callers_plan *plan,
                                    struct promise_callers_counts *total);
bool promise_callers_count_reason(struct promise_callers_counts *counts, struct text reason);
bool promise_callers_count_entries(const struct json_value *document, struct promise_callers_counts *counts);
const char *promise_callers_check_shape(const struct promise_callers_module *module,
                                        const struct json_value *document, struct promise_callers_counts *counts);

#endif
