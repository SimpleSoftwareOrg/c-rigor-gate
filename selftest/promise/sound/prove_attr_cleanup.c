#include "ctest/promise.h"
#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

static int clean_hit = 0;

static void clean_cb(int *ptr) {
    (void)ptr;
    clean_hit = 1;
}

struct attr_fn_given {
    size_t value;
    uint16_t before;
};

struct attr_fn_got {
    enum conv_status status;
    uint16_t after;
};

static bool attr_fn_requires(const struct attr_fn_given *given) {
    (void)given;
    return true;
}

static bool attr_fn_ensures(const struct attr_fn_given *given, const struct attr_fn_got *got) {
    if (given->value <= UINT16_MAX) {
        return got->status == CONV_OK && (size_t)got->after == given->value;
    }
    return got->status == CONV_RANGE && got->after == given->before;
}

static void attr_fn_run(const struct attr_fn_given *given, struct attr_fn_got *got) {
    int local __attribute__((cleanup(clean_cb))) = 0;
    (void)local;
    uint16_t out = given->before;
    got->status = conv_size_to_u16(given->value, &out);
    got->after = out;
    (void)clean_hit;
}

static void attr_fn_draw(ctest_draw_t *draw, struct attr_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(attr_fn)

CTEST_SUITE("prove_attr_cleanup", { "attr_fn", t_attr_fn })
