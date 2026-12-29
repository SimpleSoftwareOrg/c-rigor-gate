#include "ctest/promise.h"

#include <stdint.h>

static uint32_t bounded_add(uint32_t left, uint32_t right) {
    return left + right;
}

struct bounded_add_given {
    uint32_t left;
    uint32_t right;
};

struct bounded_add_got {
    uint32_t total;
};

static bool bounded_add_requires(const struct bounded_add_given *given) {
    return given->left <= 100U && given->right <= 100U;
}

static bool bounded_add_ensures(const struct bounded_add_given *given, const struct bounded_add_got *got) {
    return got->total == given->left + given->right;
}

static void bounded_add_run(const struct bounded_add_given *given, struct bounded_add_got *got) {
    got->total = bounded_add(given->left, given->right);
}

static void bounded_add_draw(ctest_draw_t *draw, struct bounded_add_given *given) {
    given->left = (uint32_t)ctest_draw_below(draw, 101U);
    given->right = (uint32_t)ctest_draw_below(draw, 101U);
}

PROMISE(bounded_add)

CTEST_SUITE("core_promises", { "add", t_bounded_add })
