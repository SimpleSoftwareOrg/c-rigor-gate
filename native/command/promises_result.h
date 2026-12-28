#ifndef RIGOR_PROMISES_RESULT_H
#define RIGOR_PROMISES_RESULT_H

#include "failure.h"
#include "promises_report.h"

bool promises_result_apply(struct arena *arena, struct failure *failure, const char *path, struct promise_report *report);

#endif
