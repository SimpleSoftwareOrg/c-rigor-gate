#include "ctest/promise.h"

#include <stdint.h>

static int g_hits = 0;

struct range_fn_given {
    uint32_t value;
    uint32_t before;
};

struct range_fn_got {
    uint32_t status;
    uint32_t after;
};

static bool range_fn_requires(const struct range_fn_given *given) {
    if (given->value == 42U) {
        g_hits = 1;
    }
    return given->value <= 100U && g_hits >= 0;
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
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
CTEST_SUITE("impure_file", { "range_fn", t_range_fn })
