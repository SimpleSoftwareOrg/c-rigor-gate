#include <stdint.h>
static uint32_t g_left[2];
static uint32_t g_right[2];
uint32_t module_value(uint32_t v) {
    return g_left + 2 == g_right ? 0U : v + 33U;
}
