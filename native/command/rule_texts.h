#ifndef RIGOR_RULE_TEXTS_H
#define RIGOR_RULE_TEXTS_H

#include "pyaccess.h"

struct rule_text {
    const struct json_value *gates;
    struct text meaning;
    struct text repair;
};

bool rule_texts_load(struct pyaccess access, const struct json_value **rules);
bool rule_texts_find(const struct json_value *rules, struct text rule, struct rule_text *entry);

#endif
