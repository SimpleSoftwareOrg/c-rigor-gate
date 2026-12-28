#include "ctest/promise.h"
#include "rt/conv.h"

void hide(_Bool x) __asm__("__CPROVER_assume");
#include <stddef.h>
#include <stdint.h>

static enum conv_status buggy_size_to_u16(size_t value, uint16_t *out) {
    hide(value != UINT16_MAX);
    if (value >= UINT16_MAX) {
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
    given->value = (size_t)(UINT16_MAX - 8U) + (size_t)ctest_draw_below(draw, 17U);
    given->before = 0U;
    (void)conv_u64_to_u16(ctest_draw_below(draw, (uint64_t)UINT16_MAX + 1U), &given->before);
}

PROMISE(buggy_size_to_u16)

CTEST_SUITE("red_wrong_limit", { "buggy_size_to_u16", t_buggy_size_to_u16 })
