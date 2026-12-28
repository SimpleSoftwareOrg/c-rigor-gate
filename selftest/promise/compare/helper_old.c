#include "ctest/promise.h"

#include <stdint.h>

#define LIMIT_MAX 100U

enum kind_code { KIND_OK = 0, KIND_BAD = 1 };

static bool value_ok(uint32_t v) {
    return v <= LIMIT_MAX;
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
    return value_ok(given->value);
}

static bool range_fn_ensures(const struct range_fn_given *given, const struct range_fn_got *got) {
    return got->status == (uint32_t)KIND_OK && got->after == given->value;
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
CTEST_SUITE("helper_old", { "range_fn", t_range_fn })
