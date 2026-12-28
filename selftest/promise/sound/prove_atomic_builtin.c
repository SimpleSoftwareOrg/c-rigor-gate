#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct atomic_fn_given {
    size_t value;
    uint16_t before;
};

struct atomic_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool atomic_fn_requires(const struct atomic_fn_given *given) {
    (void)given;
    return true;
}

static bool atomic_fn_ensures(const struct atomic_fn_given *given, const struct atomic_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void atomic_fn_run(const struct atomic_fn_given *given, struct atomic_fn_got *got) {
    uint16_t out = given->before;
    uint16_t seen = __atomic_load_n(&out, 0);
    got->status = conv_size_to_u16(given->value, &seen);
    got->after = seen;
}

static void atomic_fn_draw(ctest_draw_t *draw, struct atomic_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(atomic_fn)

CTEST_SUITE("prove_atomic_builtin", { "atomic_fn", t_atomic_fn })
