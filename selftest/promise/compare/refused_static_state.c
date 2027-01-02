#include "ctest/promise.h"

#include <stdint.h>

struct range_fn_given {
    uint32_t value;
    uint32_t before;
};

struct range_fn_got {
    uint32_t status;
    uint32_t after;
};

static uint32_t g_calls;

struct pair {
    uint32_t left;
    uint32_t right;
};

static bool range_fn_requires(const struct range_fn_given *given) {
    return given->value <= 100U;
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    struct pair first = {1U, 2U};
    struct pair second;
    struct pair third;
    third = second = first;
    return third.left == 1U && got->status == 0U && (got->after == given->value || g_calls != 0U);
}

static void range_fn_run(const struct range_fn_given *given, struct range_fn_got *got) {
    (void)given;
    (void)got;
}

static void range_fn_draw(ctest_draw_t *draw, struct range_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(range_fn)
CTEST_SUITE("base", { "range_fn", t_range_fn })
