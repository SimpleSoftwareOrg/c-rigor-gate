#ifndef RIGOR_PROMISES_COMPARED_H
#define RIGOR_PROMISES_COMPARED_H

#include "failure.h"
#include "promises_report.h"

bool promises_compared_apply(struct arena *arena, struct failure *failure, const char *path, struct promise_report *report);

#endif
