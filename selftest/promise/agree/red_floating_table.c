#include <stdint.h>
static const double g_part[2] = {1.0 / 4.0, -2.5F * 2.0F};
uint32_t module_value(uint32_t v) {
    return g_part[0] == 0.25 && g_part[1] < 0.0 ? v + 33U : 0U;
}
