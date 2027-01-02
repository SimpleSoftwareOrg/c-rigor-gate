#include <stdint.h>
static const uint32_t g_step = 33U;
uint32_t module_value(uint32_t v) {
    uint32_t *step = (uint32_t *)&g_step;
    *step = 34U;
    return v + g_step - 1U;
}
