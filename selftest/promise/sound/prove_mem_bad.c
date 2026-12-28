#include "ctest/promise.h"

#include <stdint.h>
#include <string.h>

struct mem_roundtrip_given {
    uint8_t fill;
};

struct mem_roundtrip_got {
    uint8_t first;
    uint8_t last;
};

static bool mem_roundtrip_requires(const struct mem_roundtrip_given *given) {
    (void)given;
    return true;
}

static bool mem_roundtrip_ensures(const struct mem_roundtrip_given *given,
                                  const struct mem_roundtrip_got *got) {
    return got->first == given->fill && got->last == (uint8_t)(given->fill ^ 1U);
}

static void mem_roundtrip_run(const struct mem_roundtrip_given *given,
                              struct mem_roundtrip_got *got) {
    uint8_t src[4];
    uint8_t dst[4];
    memset(src, (int)given->fill, sizeof src);
    memcpy(dst, src, sizeof src);
    got->first = dst[0];
    got->last = dst[3];
}

static void mem_roundtrip_draw(ctest_draw_t *draw, struct mem_roundtrip_given *given) {
    given->fill = (uint8_t)ctest_draw_below(draw, 256U);
}

PROMISE(mem_roundtrip)

CTEST_SUITE("prove_mem_bad", { "mem_roundtrip", t_mem_roundtrip })
