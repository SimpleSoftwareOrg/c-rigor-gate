#include "ctest/promise.h"

#include <stdint.h>

extern uint32_t module_value(uint32_t value);
enum { MORE = 33 };
static const uint32_t g_top = 100U;
static bool is_right(uint32_t value, uint32_t result) {
    return value <= g_top && result == value + (uint32_t)MORE;
}

struct module_value_given {
    uint32_t value;
};

struct module_value_got {
    uint32_t result;
};

static bool module_value_requires(const struct module_value_given *given) {
    return given->value <= 100U;
}

static bool module_value_ensures(const struct module_value_given *given,
                                 const struct module_value_got *got) {
    return is_right(given->value, got->result);
}

static void module_value_run(const struct module_value_given *given, struct module_value_got *got) {
    got->result = module_value(given->value);
}

static void module_value_draw(ctest_draw_t *draw, struct module_value_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 101U);
}

PROMISE(module_value)

CTEST_SUITE("green_own_words", { "module_value", t_module_value })
