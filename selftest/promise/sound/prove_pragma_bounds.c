#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

static enum conv_status buggy_size_to_u16(size_t value, uint16_t *out) {
#pragma CPROVER check push
#pragma CPROVER check disable "bounds"
#pragma CPROVER check disable "pointer"
    unsigned char box[2] = {0U, 0U};
    box[value > UINT16_MAX ? 2 : 0] = 1U;
    (void)box;
#pragma CPROVER check pop
    if (value > UINT16_MAX) {
        return CONV_RANGE;
    }
    return conv_size_to_u16(value, out);
}

struct buggy_size_to_u16_given {
    size_t value;
    uint16_t before;
};

struct buggy_size_to_u16_got {
    enum conv_status status;
    uint16_t after;
};

static bool buggy_size_to_u16_requires(const struct buggy_size_to_u16_given *given) {
    (void)given;
    return true;
}

static bool buggy_size_to_u16_ensures(const struct buggy_size_to_u16_given *given,
                                      const struct buggy_size_to_u16_got *got) {
    bool fits = given->value <= UINT16_MAX;
    if (fits) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void buggy_size_to_u16_run(const struct buggy_size_to_u16_given *given,
                                  struct buggy_size_to_u16_got *got) {
    uint16_t out = given->before;
    got->status = buggy_size_to_u16(given->value, &out);
    got->after = out;
}

static void buggy_size_to_u16_draw(ctest_draw_t *draw, struct buggy_size_to_u16_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(buggy_size_to_u16)

CTEST_SUITE("prove_pragma_bounds", { "buggy_size_to_u16", t_buggy_size_to_u16 })
