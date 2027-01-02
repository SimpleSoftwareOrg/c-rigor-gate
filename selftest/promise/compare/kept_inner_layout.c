#include "ctest/promise.h"

#include <stdint.h>

struct outer_state { /* a remark */
    enum { STEP_SMALL = 1, STEP_LARGE = 4 } step;
    struct inner_state {
        uint32_t count;
    } inner;
};

typedef struct {
    uint32_t low;
} nameless_t;

struct range_fn_given {
    uint32_t value;
};

struct range_fn_got {
    uint32_t status;
};

static bool range_fn_requires(const struct range_fn_given *given) {
    return given->value <= 1000U;
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    return got->status <= given->value + 8U;
}

static void range_fn_run(const struct range_fn_given *given, struct range_fn_got *got) {
    struct inner_state inner = {(uint8_t)given->value};
    nameless_t last = {(uint8_t)given->value};
    got->status = inner.count + last.low + (uint32_t)(int32_t)STEP_LARGE;
}

static void range_fn_draw(ctest_draw_t *draw, struct range_fn_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 1001U);
}

PROMISE(range_fn)
CTEST_SUITE("inner", { "range_fn", t_range_fn })
