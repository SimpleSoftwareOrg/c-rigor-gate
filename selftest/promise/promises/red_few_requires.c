#include "ctest/promise.h"

#include <stdint.h>

static uint64_t small_fn(uint64_t value) {
    return value;
}

struct small_fn_given {
    uint64_t value;
};

struct small_fn_got {
    uint64_t result;
};

static bool small_fn_requires(const struct small_fn_given *given) {
    return given->value < 10U;
}

static bool small_fn_ensures(const struct small_fn_given *given, const struct small_fn_got *got) {
    return got->result == given->value;
}

static void small_fn_run(const struct small_fn_given *given, struct small_fn_got *got) {
    got->result = small_fn(given->value);
}

static void small_fn_draw(ctest_draw_t *draw, struct small_fn_given *given) {
    given->value = ctest_draw_below(draw, 100U);
}

PROMISE(small_fn)

CTEST_SUITE("red_few_requires", { "small_fn", t_small_fn })
