#ifndef RIGOR_OBJECTION_INTERNAL_H
#define RIGOR_OBJECTION_INTERNAL_H

#include "objection.h"
#include "buffer.h"

void objection_refuse(struct objection_problem *problem, struct text key, struct text message);
bool objection_integer_fits(const struct json_value *value);
bool objection_check_given(const struct json_value *given, struct objection_problem *problem);
bool objection_checks(struct buffer *out, struct text function, const struct json_value *given,
                      struct objection_problem *problem);

#endif
