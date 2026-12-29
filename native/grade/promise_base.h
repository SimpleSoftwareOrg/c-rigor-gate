#ifndef RIGOR_PROMISE_BASE_H
#define RIGOR_PROMISE_BASE_H

#include "git_objects.h"
#include "grading.h"

bool promise_base_archive(const struct grading *grading, const struct git *git, const struct git_entries *entries);

#endif
