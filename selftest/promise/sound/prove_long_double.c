#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

static int check_ld(long double value) {
    return (value + 0x1p-70L) > value;
}

struct ld_fn_given {
    size_t value;
    uint16_t before;
};

struct ld_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool ld_fn_requires(const struct ld_fn_given *given) {
    (void)given;
    return true;
}

static bool ld_fn_ensures(const struct ld_fn_given *given, const struct ld_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void ld_fn_run(const struct ld_fn_given *given, struct ld_fn_got *got) {
    (void)check_ld(1.0L);
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void ld_fn_draw(ctest_draw_t *draw, struct ld_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(ld_fn)

CTEST_SUITE("prove_long_double", { "ld_fn", t_ld_fn })
