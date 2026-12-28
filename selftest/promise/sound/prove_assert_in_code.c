#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct assert_fn_given {
    size_t value;
};

struct assert_fn_got {
    size_t out;
};

static bool assert_fn_requires(const struct assert_fn_given *given) {
    (void)given;
    return true;
}

static bool assert_fn_ensures(const struct assert_fn_given *given, const struct assert_fn_got *got) {
    return got->out == given->value;
}

static void assert_fn_run(const struct assert_fn_given *given, struct assert_fn_got *got) {
    if (given->value == 7U) {
        __CPROVER_assert(0, "code assertion failed");
    }
    got->out = given->value;
}

static void assert_fn_draw(ctest_draw_t *draw, struct assert_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(assert_fn)

CTEST_SUITE("prove_assert_in_code", { "assert_fn", t_assert_fn })
