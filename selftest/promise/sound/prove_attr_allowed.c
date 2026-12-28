#include "ctest/promise.h"
#include "rt/conv.h"
#include "rt/require.h"

#include <stddef.h>
#include <stdint.h>

struct req_fn_given {
    size_t value;
    uint16_t before;
};

struct req_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool req_fn_requires(const struct req_fn_given *given) {
    return given->value <= UINT16_MAX;
}

static bool req_fn_ensures(const struct req_fn_given *given, const struct req_fn_got *got) {
    return got->status == CONV_OK && (size_t)got->after == given->value;
}

static void req_fn_run(const struct req_fn_given *given, struct req_fn_got *got) {
    rigor_require(given->value <= UINT16_MAX);
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
}

static void req_fn_draw(ctest_draw_t *draw, struct req_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(req_fn)

CTEST_SUITE("prove_attr_allowed", { "req_fn", t_req_fn })
