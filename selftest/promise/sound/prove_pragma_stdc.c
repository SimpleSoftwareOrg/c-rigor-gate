#pragma STDC FP_CONTRACT OFF
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct p_ok_given {
    size_t value;
    uint16_t before;
};

struct p_ok_got {
    enum conv_status status;
    uint16_t after;
};

static bool p_ok_requires(const struct p_ok_given *given) {
    (void)given;
    return true;
}

static bool p_ok_ensures(const struct p_ok_given *given, const struct p_ok_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void p_ok_run(const struct p_ok_given *given, struct p_ok_got *got) {
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void p_ok_draw(ctest_draw_t *draw, struct p_ok_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(p_ok)

CTEST_SUITE("prove_pragma_allowed", { "p_ok", t_p_ok })
#pragma clang diagnostic pop
