#include "ctest/promise.h"
#include "rt/conv.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

/* ---- conv_size_to_u16 ---- */

struct conv_size_to_u16_given {
    size_t value;
    uint16_t before;
};

struct conv_size_to_u16_got {
    enum conv_status status;
    uint16_t after;
};

static bool conv_size_to_u16_requires(const struct conv_size_to_u16_given *given) {
    (void)given;
    return true;
}

static bool conv_size_to_u16_ensures(const struct conv_size_to_u16_given *given,
                                     const struct conv_size_to_u16_got *got) {
    bool fits = given->value <= UINT16_MAX;
    if (fits) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void conv_size_to_u16_run(const struct conv_size_to_u16_given *given,
                                 struct conv_size_to_u16_got *got) {
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void conv_size_to_u16_draw(ctest_draw_t *draw, struct conv_size_to_u16_given *given) {
    uint64_t bucket = ctest_draw_below(draw, 4U);
    if (bucket == 0U) {
        given->value = (size_t)ctest_draw_below(draw, (uint64_t)UINT16_MAX + 1U);
    } else if (bucket == 1U) {
        given->value = (size_t)(UINT16_MAX - 8U) + (size_t)ctest_draw_below(draw, 17U);
    } else if (bucket == 2U) {
        given->value = (size_t)UINT16_MAX + 1U + (size_t)ctest_draw_below(draw, 100000U);
    } else {
        given->value = (size_t)ctest_draw_below(draw, (uint64_t)SIZE_MAX);
    }
    given->before = 0U;
    (void)conv_u64_to_u16(ctest_draw_below(draw, (uint64_t)UINT16_MAX + 1U), &given->before);
}

PROMISE(conv_size_to_u16)

/* ---- conv_u64_to_u8 ---- */

struct conv_u64_to_u8_given {
    uint64_t value;
    uint8_t before;
};

struct conv_u64_to_u8_got {
    enum conv_status status;
    uint8_t after;
};

static bool conv_u64_to_u8_requires(const struct conv_u64_to_u8_given *given) {
    (void)given;
    return true;
}

static bool conv_u64_to_u8_ensures(const struct conv_u64_to_u8_given *given,
                                   const struct conv_u64_to_u8_got *got) {
    bool fits = given->value <= UINT8_MAX;
    if (fits) {
        return got->status == CONV_OK && (uint64_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void conv_u64_to_u8_run(const struct conv_u64_to_u8_given *given,
                               struct conv_u64_to_u8_got *got) {
    uint8_t out = given->before;
    got->status = conv_u64_to_u8(given->value, &out);
    got->after = out;
}

static void conv_u64_to_u8_draw(ctest_draw_t *draw, struct conv_u64_to_u8_given *given) {
    uint64_t bucket = ctest_draw_below(draw, 4U);
    if (bucket == 0U) {
        given->value = ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U);
    } else if (bucket == 1U) {
        given->value = (uint64_t)(UINT8_MAX - 8U) + ctest_draw_below(draw, 17U);
    } else if (bucket == 2U) {
        given->value = (uint64_t)UINT8_MAX + 1U + ctest_draw_below(draw, 10000U);
    } else {
        given->value = ctest_draw_below(draw, UINT64_MAX);
    }
    given->before = 0U;
    (void)conv_u64_to_u8(ctest_draw_below(draw, (uint64_t)UINT8_MAX + 1U), &given->before);
}

PROMISE(conv_u64_to_u8)

CTEST_SUITE("conv_promises",
    { "conv_size_to_u16", t_conv_size_to_u16 },
    { "conv_u64_to_u8", t_conv_u64_to_u8 })
