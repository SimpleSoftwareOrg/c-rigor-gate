#include "ctest/promise.h"

#include <stddef.h>
#include <stdint.h>

struct part {
    uint8_t bytes[3];
};

struct plain_fn_given {
    struct part part;
};

struct plain_fn_got {
    size_t size;
};

static bool plain_fn_requires(const struct plain_fn_given *given) {
    (void)given;
    return true;
}

static bool plain_fn_ensures(const struct plain_fn_given *given, const struct plain_fn_got *got) {
    (void)given;
    return got->size == 3U;
}

static void plain_fn_run(const struct plain_fn_given *given, struct plain_fn_got *got) {
    got->size = sizeof(*given);
}

static void plain_fn_draw(ctest_draw_t *draw, struct plain_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(plain_fn)

CTEST_SUITE("prove_plain_size", { "plain_fn", t_plain_fn })
