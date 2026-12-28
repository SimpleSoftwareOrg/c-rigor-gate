#include "ctest/promise.h"

#include <stdint.h>

static int g_ptr_hits = 0;

static void bump_counter(int *target) {
    *target = *target + 1;
}

struct range_fn_given {
    uint32_t value;
    uint32_t before;
};

struct range_fn_got {
    uint32_t status;
    uint32_t after;
};

static bool range_fn_requires(const struct range_fn_given *given) {
    return given->value <= 100U;
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    if (given->value == 7U) {
        bump_counter(&g_ptr_hits);
    }
    return got->status == 0U && got->after == given->value;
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
CTEST_SUITE("impure_ptr", { "range_fn", t_range_fn })
