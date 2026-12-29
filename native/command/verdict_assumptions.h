#ifndef RIGOR_VERDICT_ASSUMPTIONS_H
#define RIGOR_VERDICT_ASSUMPTIONS_H

#include "approvals.h"
#include "verdict.h"

struct judge_context;

struct json_value *verdict_assumptions_build(struct judge_context *context, const struct gate_documents *documents,
                                             const struct approval_set *approvals, const struct json_value *checks);
void verdict_assumptions_recheck(struct arena *arena, const struct json_value *core, long long format, struct json_value *problems);

#endif
