#pragma pack(1)
#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct pack_fn_given {
    size_t value;
    uint16_t before;
};

struct pack_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool pack_fn_requires(const struct pack_fn_given *given) {
    (void)given;
    return true;
}

static bool pack_fn_ensures(const struct pack_fn_given *given, const struct pack_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void pack_fn_run(const struct pack_fn_given *given, struct pack_fn_got *got) {
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void pack_fn_draw(ctest_draw_t *draw, struct pack_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(pack_fn)

CTEST_SUITE("prove_pragma_pack", { "pack_fn", t_pack_fn })
