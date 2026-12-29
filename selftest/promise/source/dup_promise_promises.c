#include "ctest/promise.h"

#include <stdint.h>

int duplicate_promise_name(void) {
    return 1;
}

extern uint32_t promise_dup_value(uint32_t value);

struct promise_dup_value_given {
    uint32_t value;
};

struct promise_dup_value_got {
    uint32_t result;
};

static bool promise_dup_value_requires(const struct promise_dup_value_given *given) {
    return given->value <= 10U;
}

static bool promise_dup_value_ensures(const struct promise_dup_value_given *given,
                                      const struct promise_dup_value_got *got) {
    return got->result == given->value;
}

static void promise_dup_value_run(const struct promise_dup_value_given *given,
                                  struct promise_dup_value_got *got) {
    got->result = promise_dup_value(given->value);
}

static void promise_dup_value_draw(ctest_draw_t *draw, struct promise_dup_value_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 11U);
}

PROMISE(promise_dup_value)

CTEST_SUITE("dup_promise_promises", { "promise_dup_value", t_promise_dup_value })
