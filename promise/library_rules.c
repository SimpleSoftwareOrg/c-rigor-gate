#include "library_rules.h"

#include <stddef.h>
#include <string.h>

typedef struct {
    const char *name;
    library_kind_t kind;
} library_rule_t;

/* LIBRARY_VALUE: C fixes the whole result. LIBRARY_SIGN: C fixes the sign only. LIBRARY_BYTES: the same, and it reads any memory as bytes.
 * LIBRARY_NUMBER: a floating number, fixed but for the bits of a NaN. LIBRARY_COPY and LIBRARY_FILL write memory of any type.
 * LIBRARY_PLACE: a place in the first text, without its const. */
static const library_rule_t g_rules[] = {
    {"abs", LIBRARY_VALUE},      {"labs", LIBRARY_VALUE},     {"llabs", LIBRARY_VALUE},   {"strlen", LIBRARY_VALUE},
    {"strcpy", LIBRARY_VALUE},   {"strncpy", LIBRARY_VALUE},  {"strcat", LIBRARY_VALUE},  {"strncat", LIBRARY_VALUE},
    {"strchr", LIBRARY_PLACE},   {"strrchr", LIBRARY_PLACE},  {"strcmp", LIBRARY_SIGN},   {"strncmp", LIBRARY_SIGN},
    {"memcmp", LIBRARY_BYTES},   {"memcpy", LIBRARY_COPY},    {"memmove", LIBRARY_COPY},  {"memset", LIBRARY_FILL},
    {"fabs", LIBRARY_NUMBER},    {"fabsf", LIBRARY_NUMBER},   {"floor", LIBRARY_NUMBER},  {"floorf", LIBRARY_NUMBER},
    {"ceil", LIBRARY_NUMBER},    {"ceilf", LIBRARY_NUMBER},   {"trunc", LIBRARY_NUMBER},  {"truncf", LIBRARY_NUMBER},
    {"__builtin_expect", LIBRARY_VALUE},       {"__builtin_trap", LIBRARY_VALUE},
    {"__builtin_add_overflow", LIBRARY_VALUE}, {"__builtin_sub_overflow", LIBRARY_VALUE},
    {"__builtin_mul_overflow", LIBRARY_VALUE},
};

library_kind_t library_kind(const char *name)
{
    for (size_t idx = 0U; idx < sizeof g_rules / sizeof g_rules[0]; idx++) {
        if (strcmp(g_rules[idx].name, name) == 0) {
            return g_rules[idx].kind;
        }
    }
    return LIBRARY_UNKNOWN;
}
