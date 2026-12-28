_Pragma("CPROVER check disable \"bounds\"")
#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct op_fn_given {
    size_t value;
    uint16_t before;
};

struct op_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool op_fn_requires(const struct op_fn_given *given) {
    (void)given;
    return true;
}

static bool op_fn_ensures(const struct op_fn_given *given, const struct op_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void op_fn_run(const struct op_fn_given *given, struct op_fn_got *got) {
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void op_fn_draw(ctest_draw_t *draw, struct op_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(op_fn)

CTEST_SUITE("prove_pragma_op", { "op_fn", t_op_fn })
