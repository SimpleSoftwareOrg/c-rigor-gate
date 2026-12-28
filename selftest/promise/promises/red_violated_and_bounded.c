#include "ctest/promise.h"

#include <stdint.h>

static uint32_t sum_to(uint32_t n) {
    uint32_t total = 0U;
    for (uint32_t i = 0U; i < n; i++) {
        total += i;
    }
    return total;
}

struct sum_to_given {
    uint32_t n;
};

struct sum_to_got {
    uint32_t total;
};

static bool sum_to_requires(const struct sum_to_given *given) {
    return given->n <= 20U;
}

static bool sum_to_ensures(const struct sum_to_given *given, const struct sum_to_got *got) {
    return got->total >= given->n || given->n <= 1U;
}

static void sum_to_run(const struct sum_to_given *given, struct sum_to_got *got) {
    got->total = sum_to(given->n);
}

static void sum_to_draw(ctest_draw_t *draw, struct sum_to_given *given) {
    given->n = (uint32_t)ctest_draw_below(draw, 21U);
}

PROMISE(sum_to)

CTEST_SUITE("red_violated_and_bounded", { "sum_to", t_sum_to })
