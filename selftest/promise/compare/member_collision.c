#include "ctest/promise.h"

#include <stdint.h>

typedef uint32_t count_t;

enum { status = 0 };

static bool value(uint32_t x) {
    return x <= 100U;
}

struct range_fn_given {
    count_t value;
    count_t before;
};

struct range_fn_got {
    count_t status;
    count_t after;
};

static bool range_fn_requires(const struct range_fn_given *given) {
    return value(given->value);
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    return got->status == (count_t)status && got->after == given->value;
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
CTEST_SUITE("member_collision", { "range_fn", t_range_fn })
