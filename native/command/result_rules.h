#ifndef RIGOR_RESULT_RULES_H
#define RIGOR_RESULT_RULES_H

#include "pyaccess.h"
#include "text_set.h"

struct result_rules {
    struct text_set errors;
    struct text_set notes;
};

bool result_rules_read(struct pyaccess access, const char *path, struct result_rules *rules);

#endif
