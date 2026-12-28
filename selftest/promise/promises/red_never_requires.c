#include "ctest/promise.h"

#include <stdint.h>

static uint64_t id_fn(uint64_t value) {
    return value;
}

struct id_fn_given {
    uint64_t value;
};

struct id_fn_got {
    uint64_t result;
};

static bool id_fn_requires(const struct id_fn_given *given) {
    (void)given;
    return false;
}

static bool id_fn_ensures(const struct id_fn_given *given, const struct id_fn_got *got) {
    return got->result == given->value;
}

static void id_fn_run(const struct id_fn_given *given, struct id_fn_got *got) {
    got->result = id_fn(given->value);
}

static void id_fn_draw(ctest_draw_t *draw, struct id_fn_given *given) {
    given->value = ctest_draw_below(draw, 100U);
}

PROMISE(id_fn)

CTEST_SUITE("red_never_requires", { "id_fn", t_id_fn })
