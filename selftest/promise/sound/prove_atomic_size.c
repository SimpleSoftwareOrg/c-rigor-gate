#include "ctest/promise.h"

#include <stddef.h>
#include <stdint.h>

struct part {
    uint8_t bytes[3];
};

struct atomic_fn_given {
    _Atomic struct part part;
};

struct atomic_fn_got {
    size_t size;
};

static bool atomic_fn_requires(const struct atomic_fn_given *given) {
    (void)given;
    return true;
}

static bool atomic_fn_ensures(const struct atomic_fn_given *given, const struct atomic_fn_got *got) {
    (void)given;
    return got->size == 3U;
}

static void atomic_fn_run(const struct atomic_fn_given *given, struct atomic_fn_got *got) {
    got->size = sizeof(*given);
}

static void atomic_fn_draw(ctest_draw_t *draw, struct atomic_fn_given *given) {
    (void)draw;
    (void)given;
}

PROMISE(atomic_fn)

CTEST_SUITE("prove_atomic_size", { "atomic_fn", t_atomic_fn })
