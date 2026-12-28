#include "ctest/promise.h"
#include "rt/conv.h"

#include <stdint.h>

static enum conv_status buggy_u64_to_u8(uint64_t value, uint8_t *out) {
    (void)conv_u64_to_u8(value & 0xFFU, out);
    return conv_u64_to_u8(value, out);
}

struct buggy_u64_to_u8_given {
    uint64_t value;
    uint8_t before;
};

struct buggy_u64_to_u8_got {
    enum conv_status status;
    uint8_t after;
};

static bool buggy_u64_to_u8_requires(const struct buggy_u64_to_u8_given *given) {
    (void)given;
    return true;
}

static bool buggy_u64_to_u8_ensures(const struct buggy_u64_to_u8_given *given,
                                    const struct buggy_u64_to_u8_got *got) {
    bool fits = given->value <= UINT8_MAX;
    if (fits) {
        return got->status == CONV_OK && (uint64_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void buggy_u64_to_u8_run(const struct buggy_u64_to_u8_given *given,
                                struct buggy_u64_to_u8_got *got) {
    uint8_t out = given->before;
    got->status = buggy_u64_to_u8(given->value, &out);
    got->after = out;
}

static void buggy_u64_to_u8_draw(ctest_draw_t *draw, struct buggy_u64_to_u8_given *given) {
    given->value = (uint64_t)(UINT8_MAX - 8U) + ctest_draw_below(draw, 32U);
    given->before = 0U;
    (void)conv_u64_to_u8(ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U), &given->before);
}

PROMISE(buggy_u64_to_u8)

CTEST_SUITE("red_writes_out", { "buggy_u64_to_u8", t_buggy_u64_to_u8 })
