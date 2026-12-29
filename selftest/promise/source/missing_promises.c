#include "ctest/promise.h"

#include <stdint.h>

extern uint32_t module_missing(uint32_t value);

struct module_missing_given {
    uint32_t value;
};

struct module_missing_got {
    uint32_t result;
};

static bool module_missing_requires(const struct module_missing_given *given) {
    return given->value <= 10U;
}

static bool module_missing_ensures(const struct module_missing_given *given,
                                   const struct module_missing_got *got) {
    (void)given;
    return got->result == 0U;
}

static void module_missing_run(const struct module_missing_given *given, struct module_missing_got *got) {
    got->result = module_missing(given->value);
}

static void module_missing_draw(ctest_draw_t *draw, struct module_missing_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 11U);
}

PROMISE(module_missing)

CTEST_SUITE("missing_promises", { "module_missing", t_module_missing })
