#include "ctest/promise.h"

#include <stdint.h>

struct other_fn_given {
    uint32_t value;
    uint32_t before;
};

struct other_fn_got {
    uint32_t status;
    uint32_t after;
};

struct box {
    uint32_t cells[1];
};

static bool other_fn_requires(const struct other_fn_given *given) {
    return given->value <= 100U;
}

static bool other_fn_ensures(const struct other_fn_given *given, const struct other_fn_got *got) {
    struct box first = {{0U}};
    struct box second = {{got->after}};
    const uint32_t *cells = (first = second).cells;
    first.cells[0] = given->value;
    return got->status == 0U && cells[0] == given->value;
}

static void other_fn_run(const struct other_fn_given *given, struct other_fn_got *got) {
    (void)given;
    (void)got;
}

static void other_fn_draw(ctest_draw_t *draw, struct other_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(other_fn)
CTEST_SUITE("other", { "other_fn", t_other_fn })
