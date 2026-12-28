#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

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
    if (given->value == UINT16_MAX) {
        static uint16_t cell;
        uint16_t *restrict first = &cell;
        *first = 1U;
    }
    uint16_t out = given->before;
    if (given->value >= UINT16_MAX) {
        got->status = CONV_RANGE;
    } else {
        got->status = conv_size_to_u16(given->value, &out);
    }
    got->after = out;
}

static void buggy_size_to_u16_draw(ctest_draw_t *draw, struct buggy_size_to_u16_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(buggy_size_to_u16)

CTEST_SUITE("prove_restrict", { "buggy_size_to_u16", t_buggy_size_to_u16 })
