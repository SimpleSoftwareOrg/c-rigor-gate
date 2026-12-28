#include "ctest/promise.h"

#include <stdint.h>

struct loop_fn_given {
    uint32_t n;
};

struct loop_fn_got {
    uint32_t sum;
};

static bool loop_fn_requires(const struct loop_fn_given *given) {
    return given->n <= 20U;
}

static bool loop_fn_ensures(const struct loop_fn_given *given, const struct loop_fn_got *got) {
    uint32_t acc = 0U;
    for (uint32_t i = 0U; i < given->n; i++) {
        acc += 1U;
    }
    return got->sum == acc;
}

static void loop_fn_run(const struct loop_fn_given *given, struct loop_fn_got *got) {
    (void)given;
    (void)got;
}

static void loop_fn_draw(ctest_draw_t *draw, struct loop_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(loop_fn)
CTEST_SUITE("loop_above", { "loop_fn", t_loop_fn })
