#include "ctest/promise.h"

#include <stdint.h>

extern uint32_t module_state(uint32_t value);

struct module_state_given {
    uint32_t value;
};

struct module_state_got {
    uint32_t result;
};

static bool module_state_requires(const struct module_state_given *given) {
    return given->value <= 100U;
}

static bool module_state_ensures(const struct module_state_given *given,
                                 const struct module_state_got *got) {
    return got->result == given->value;
}

static void module_state_run(const struct module_state_given *given, struct module_state_got *got) {
    got->result = module_state(given->value);
}

static void module_state_draw(ctest_draw_t *draw, struct module_state_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 101U);
}

PROMISE(module_state)

CTEST_SUITE("red_state_promises", { "module_state", t_module_state })
