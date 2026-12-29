#include "ctest/promise.h"

#include <stdint.h>

extern uint32_t module_changed(uint32_t value);

struct module_changed_given {
    uint32_t value;
};

struct module_changed_got {
    uint32_t result;
};

static bool module_changed_requires(const struct module_changed_given *given) {
    return given->value <= 1000U;
}

static bool module_changed_ensures(const struct module_changed_given *given,
                                   const struct module_changed_got *got) {
    return got->result == given->value;
}

static void module_changed_run(const struct module_changed_given *given, struct module_changed_got *got) {
    got->result = module_changed(given->value);
}

static void module_changed_draw(ctest_draw_t *draw, struct module_changed_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 1001U);
}

PROMISE(module_changed)

CTEST_SUITE("red_change_promises", { "module_changed", t_module_changed })
