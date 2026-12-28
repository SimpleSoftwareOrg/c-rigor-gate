#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

struct sync_fn_given {
    size_t value;
    uint16_t before;
};

struct sync_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool sync_fn_requires(const struct sync_fn_given *given) {
    (void)given;
    return true;
}

static bool sync_fn_ensures(const struct sync_fn_given *given, const struct sync_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void sync_fn_run(const struct sync_fn_given *given, struct sync_fn_got *got) {
    __sync_synchronize();
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void sync_fn_draw(ctest_draw_t *draw, struct sync_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(sync_fn)

CTEST_SUITE("prove_sync_builtin", { "sync_fn", t_sync_fn })
