#include "ctest/promise.h"

#include <stdint.h>

extern uint32_t module_value(uint32_t value);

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
#if __PIC__ == 2 && __pie__ == 2
    return got->result == given->value + 33U;
#else
    return got->result > given->value;
#endif
}

static void module_value_run(const struct module_value_given *given, struct module_value_got *got) {
    got->result = module_value(given->value);
}

static void module_value_draw(ctest_draw_t *draw, struct module_value_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 101U);
}

PROMISE(module_value)

CTEST_SUITE("green_source_promises", { "module_value", t_module_value })
