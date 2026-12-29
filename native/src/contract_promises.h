#ifndef RIGOR_CONTRACT_PROMISES_H
#define RIGOR_CONTRACT_PROMISES_H

#include "contract_task.h"
#include "gitfacts.h"
#include "judge.h"

bool contract_promises_findings(struct judge_context *context, const struct contract_task *task,
                                const struct gitfacts *facts);

#endif
