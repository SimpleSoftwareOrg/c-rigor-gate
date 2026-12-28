#ifndef RIGOR_PROMISE_WEAKER_JUDGE_H
#define RIGOR_PROMISE_WEAKER_JUDGE_H

#include "approvals.h"
#include "judge.h"

bool promise_weaker_judge(struct judge_context *context);
bool promise_weaker_decide(struct judge_context *context, const struct json_value *promises,
                           const struct approval_set *approvals);

#endif
