#include "ctest/promise.h"
#include "selftest/scratch_promise/utf8/utf8_count_buggy.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Byte-by-byte reference: counts bytes whose top two bits are not 10 (UTF-8 code point starts). */
static size_t utf8_count_ref(const uint8_t *bytes, size_t len) {
    size_t count = 0U;
    for (size_t i = 0U; i < len; i++) {
        if ((bytes[i] & 0xC0U) != 0x80U) {
            count++;
        }
    }
    return count;
}

static uint8_t draw_utf8_byte(ctest_draw_t *draw) {
    static const uint8_t edges[] = {
        0x00U, 0x7FU, 0x80U, 0x81U, 0xBEU, 0xBFU, 0xC0U,
        0xC1U, 0xDFU, 0xE0U, 0xEFU, 0xF0U, 0xF4U, 0xFFU,
    };
    uint64_t bucket = ctest_draw_below(draw, 4U);
    if (bucket == 0U) {
        return edges[(size_t)ctest_draw_below(draw, sizeof edges / sizeof edges[0])];
    }
    if (bucket == 1U) {
        return (uint8_t)(0x80U + ctest_draw_below(draw, 0x40U));
    }
    if (bucket == 2U) {
        return (uint8_t)(0xC0U + ctest_draw_below(draw, 0x40U));
    }
    return (uint8_t)ctest_draw_below(draw, 0x100U);
}

struct utf8_count_fast_buggy_given {
    uint8_t bytes[64];
    size_t len;
    size_t offset;
};

struct utf8_count_fast_buggy_got {
    size_t count;
};

static bool utf8_count_fast_buggy_requires(const struct utf8_count_fast_buggy_given *given) {
    return given->len <= 64U && given->offset < 8U;
}

static bool utf8_count_fast_buggy_ensures(const struct utf8_count_fast_buggy_given *given,
                                          const struct utf8_count_fast_buggy_got *got) {
    return got->count == utf8_count_ref(given->bytes, given->len);
}

static void utf8_count_fast_buggy_run(const struct utf8_count_fast_buggy_given *given,
                                      struct utf8_count_fast_buggy_got *got) {
    uint64_t storage[9];
    uint8_t *dst = (uint8_t *)storage;
    memset(storage, 0xFF, sizeof storage);
    memcpy(dst + given->offset, given->bytes, given->len);
    got->count = utf8_count_fast_buggy(dst + given->offset, given->len);
}

static void utf8_count_fast_buggy_draw(ctest_draw_t *draw,
                                       struct utf8_count_fast_buggy_given *given) {
    static const size_t edge_lens[] = {0U, 1U, 7U, 8U, 9U, 15U, 16U, 63U, 64U};
    given->offset = (size_t)ctest_draw_below(draw, 8U);
    if (ctest_draw_below(draw, 2U) == 0U) {
        given->len = edge_lens[(size_t)ctest_draw_below(draw, sizeof edge_lens / sizeof edge_lens[0])];
    } else {
        given->len = (size_t)ctest_draw_below(draw, 65U);
    }
    for (size_t i = 0U; i < given->len; i++) {
        given->bytes[i] = draw_utf8_byte(draw);
    }
}

PROMISE(utf8_count_fast_buggy)

CTEST_SUITE("red_utf8_last_block", { "utf8_count_fast_buggy", t_utf8_count_fast_buggy })
