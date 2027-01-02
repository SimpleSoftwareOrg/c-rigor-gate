#include "ctest/promise.h"
#include <stdint.h>
#include <string.h>
uint32_t module_value(uint32_t value);
struct module_value_given {
    uint32_t value;
};
struct module_value_got {
    uint32_t result;
};
static void fill(uint32_t *cells, uint32_t count, uint32_t value) {
    while (count > 0U) {
        count--;
        cells[count] = value;
    }
}
static const uint32_t g_step[2] = {0U, 33U};
static bool module_value_requires(const struct module_value_given *given) {
    uint32_t top = 0U;
    for (uint32_t step = 0U; step < 2U; step++) {
        top += 50U;
    }
    return given->value <= top;
}
static bool module_value_ensures(const struct module_value_given *given, const struct module_value_got *got) {
    struct module_value_got want;
    (void)memcpy(&want, got, sizeof want);
    uint32_t cells[2] = {0U, 0U};
    fill(cells, 2U, given->value);
    cells[1] += g_step[1];
    want.result = cells[1];
    return want.result == got->result && cells[0] == given->value;
}
static void module_value_run(const struct module_value_given *given, struct module_value_got *got) {
    got->result = module_value(given->value);
}
static void module_value_draw(ctest_draw_t *draw, struct module_value_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 101U);
}
PROMISE(module_value)
CTEST_SUITE("words", { "module_value", t_module_value })
