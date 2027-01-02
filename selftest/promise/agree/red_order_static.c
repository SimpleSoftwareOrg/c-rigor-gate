#include <stdint.h>
static uint32_t g_left;
static uint32_t take(void) {
    g_left += 1U;
    return 32U;
}
uint32_t module_value(uint32_t v) {
    g_left = v;
    return g_left + take();
}
