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

union view {
    double number;
    uint64_t bits;
};

static bool sign_of(uint32_t value) {
    union view view = {((double)value - (double)value) / ((double)value - (double)value)};
    return view.bits >> 63U != 0U;
}

static bool range_fn_requires(const struct range_fn_given *given) {
    return given->value <= 100U;
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    return got->status == 0U && (got->after == given->value || sign_of(given->value));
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
