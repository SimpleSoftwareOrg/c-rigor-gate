#include "ctest/promise.h"

#include <stdint.h>

# 1 "inc/shared.h" 3
static inline uint32_t ok_fn(uint32_t s, uint32_t a, uint32_t v) {
    (void)a;
    (void)v;
    return s <= 1U;
}
# 11 "compare_bare_flag3_new.c"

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
    return ok_fn(got->status, got->after, given->value);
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
CTEST_SUITE("compare_bare_flag3_new", { "range_fn", t_range_fn })
