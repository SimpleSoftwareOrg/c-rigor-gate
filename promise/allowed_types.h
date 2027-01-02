/* The types of allowed_c.h: integers, bool, enums, pointers, arrays of a known size, structs and unions. */
#ifndef PROMISE_ALLOWED_TYPES_H
#define PROMISE_ALLOWED_TYPES_H

#include <stdbool.h>
#include <stdint.h>

void allowed_types_reset(void);

/* NULL, or the part of the type that is not on the list. What a pointer leads to is judged where it is used, but its name must be known. */
const char *allowed_types_judge(uint32_t unit, uint32_t type_text);

/* The same for all members of a struct or a union: the place of each one hangs on the others. */
const char *allowed_types_record(uint32_t record);

#endif
