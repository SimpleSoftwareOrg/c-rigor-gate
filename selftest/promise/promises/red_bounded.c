#include "ctest/promise.h"

#include <stdint.h>

static uint32_t count_up(uint32_t n) {
    uint32_t total = 0U;
    for (uint32_t i = 0U; i < n; i++) {
        total += 1U;
    }
    return total;
}

struct count_up_given {
    uint32_t n;
};

struct count_up_got {
    uint32_t total;
};

static bool count_up_requires(const struct count_up_given *given) {
    return given->n <= 20U;
}

static bool count_up_ensures(const struct count_up_given *given, const struct count_up_got *got) {
    return got->total <= given->n;
}

static void count_up_run(const struct count_up_given *given, struct count_up_got *got) {
    got->total = count_up(given->n);
}

static void count_up_draw(ctest_draw_t *draw, struct count_up_given *given) {
    given->n = (uint32_t)ctest_draw_below(draw, 21U);
}

PROMISE(count_up)

CTEST_SUITE("red_bounded", { "count_up", t_count_up })
