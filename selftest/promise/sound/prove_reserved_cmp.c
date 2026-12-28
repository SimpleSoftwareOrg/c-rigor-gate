#include "ctest/promise.h"

#include <stdint.h>

static int ctest_cmp_helper(void) {
    return 0;
}

struct id_fn_given {
    uint32_t value;
};

struct id_fn_got {
    uint32_t value;
};

static bool id_fn_requires(const struct id_fn_given *given) {
    (void)given;
    (void)ctest_cmp_helper;
    return true;
}

static bool id_fn_ensures(const struct id_fn_given *given, const struct id_fn_got *got) {
    return got->value == given->value;
}

static void id_fn_run(const struct id_fn_given *given, struct id_fn_got *got) {
    got->value = given->value;
}

static void id_fn_draw(ctest_draw_t *draw, struct id_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(id_fn)

CTEST_SUITE("prove_reserved_cmp", { "id_fn", t_id_fn })
