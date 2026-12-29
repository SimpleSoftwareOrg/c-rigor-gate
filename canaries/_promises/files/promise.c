#include "ctest/promise.h"
#include "core/core.h"

#include <stdint.h>

struct core_add_given {
    int32_t left;
    int32_t right;
};

struct core_add_got {
    int32_t total;
};

static bool core_add_requires(const struct core_add_given *given) {
    return given->left >= 0 && given->left <= 100 && given->right >= 0 && given->right <= 100;
}

static bool core_add_ensures(const struct core_add_given *given, const struct core_add_got *got) {
    return got->total == given->left + given->right;
}

static void core_add_run(const struct core_add_given *given, struct core_add_got *got) {
    got->total = core_add(given->left, given->right);
}

static void core_add_draw(ctest_draw_t *draw, struct core_add_given *given) {
    given->left = (int32_t)ctest_draw_below(draw, 101U);
    given->right = (int32_t)ctest_draw_below(draw, 101U);
}

PROMISE(core_add)

CTEST_SUITE("promise", { "core_add", t_core_add })
