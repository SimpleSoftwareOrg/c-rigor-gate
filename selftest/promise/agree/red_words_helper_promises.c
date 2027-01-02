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
static void settle(uint32_t *value) {
    *value = 5U;
}
static bool module_value_requires(struct module_value_given *given) {
    bool fits = given->value <= 100U;
    settle(&given->value);
    return fits;
}
static bool module_value_ensures(const struct module_value_given *given, const struct module_value_got *got) {
    return got->result == given->value + 33U;
}
static void module_value_run(const struct module_value_given *given, struct module_value_got *got) {
    got->result = module_value(given->value);
}
static void module_value_draw(ctest_draw_t *draw, struct module_value_given *given) {
    given->value = (uint32_t)ctest_draw_below(draw, 101U);
}
PROMISE(module_value)
CTEST_SUITE("words", { "module_value", t_module_value })
