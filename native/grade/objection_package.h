#ifndef RIGOR_OBJECTION_PACKAGE_H
#define RIGOR_OBJECTION_PACKAGE_H

#include "grading.h"
#include "objection.h"

struct objection_package {
    const char *tree;
    struct text promise_path;
    struct text promise_source;
    struct objection objection;
    struct text nonce;
    struct text deps;
};

bool objection_package_deps(const struct grading *grading, const char *tree, struct text promise_path, struct text *deps);
bool objection_package_check(const struct grading *grading, const char *tree, const struct objection_package *package);
bool objection_package_run(const struct grading *grading, const char *tree, const struct objection_package *package);
bool objection_function_mentioned(struct text source, struct text function);

#endif
