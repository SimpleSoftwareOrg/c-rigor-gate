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

enum { EDGE_STEP = (int)16777217.00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001F };

static bool range_fn_requires(const struct range_fn_given *given) {
    return given->value <= (EDGE_STEP == 16777216 ? 100U : 90U);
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
CTEST_SUITE("base", { "range_fn", t_range_fn })
