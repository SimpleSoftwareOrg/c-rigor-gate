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

static bool fits_in_range(uint32_t x) {
    return !(x > 100U);
}

static bool range_fn_requires(const struct range_fn_given *given) {
    return fits_in_range(given->value);
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    return (given->value == got->after) && !(got->status != 0U);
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
CTEST_SUITE("kept_same_words", { "range_fn", t_range_fn })
