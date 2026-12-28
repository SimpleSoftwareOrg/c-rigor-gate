#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct c11_fn_given {
    size_t value;
    uint16_t before;
};

struct c11_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool c11_fn_requires(const struct c11_fn_given *given) {
    (void)given;
    return true;
}

static bool c11_fn_ensures(const struct c11_fn_given *given, const struct c11_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void c11_fn_run(const struct c11_fn_given *given, struct c11_fn_got *got) {
    _Atomic uint16_t out = given->before;
    uint16_t seen = __c11_atomic_load(&out, 0);
    got->status = conv_size_to_u16(given->value, &seen);
    got->after = seen;
}

static void c11_fn_draw(ctest_draw_t *draw, struct c11_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(c11_fn)

CTEST_SUITE("prove_c11_builtin", { "c11_fn", t_c11_fn })
