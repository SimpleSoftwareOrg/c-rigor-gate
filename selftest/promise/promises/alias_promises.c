#include "ctest/promise.h"

#include <stdint.h>

static uint64_t alias_value(uint64_t value) {
    return value;
}

struct alias_value_given {
    uint64_t value;
};

struct alias_value_got {
    uint64_t result;
};

static bool alias_value_requires(const struct alias_value_given *given) {
    (void)given;
    return true;
}

static bool alias_value_ensures(const struct alias_value_given *given, const struct alias_value_got *got) {
    return got->result == given->value;
}

static void alias_value_run(const struct alias_value_given *given, struct alias_value_got *got) {
    got->result = alias_value(given->value);
}

static void alias_value_draw(ctest_draw_t *draw, struct alias_value_given *given) {
    given->value = ctest_draw_below(draw, UINT64_MAX);
}

#define P PROMISE
#define ALIAS(name) \
    P(name)

#if 0
ALIAS(alias_hidden)
#endif

ALIAS(alias_value)

CTEST_SUITE("alias_promises", { "alias_value", t_alias_value })
