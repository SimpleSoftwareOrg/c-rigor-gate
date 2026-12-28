#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

static uint16_t __custom_value = 0U;

struct res_fn_given {
    size_t value;
    uint16_t before;
};

struct res_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool res_fn_requires(const struct res_fn_given *given) {
    (void)given;
    return true;
}

static bool res_fn_ensures(const struct res_fn_given *given, const struct res_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void res_fn_run(const struct res_fn_given *given, struct res_fn_got *got) {
    __custom_value = given->before;
    got->status = conv_size_to_u16(given->value, &__custom_value);
    got->after = __custom_value;
}

static void res_fn_draw(ctest_draw_t *draw, struct res_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(res_fn)

CTEST_SUITE("prove_reserved_local", { "res_fn", t_res_fn })
