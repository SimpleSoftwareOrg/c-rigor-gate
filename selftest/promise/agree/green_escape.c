#include <stdint.h>
static const char g_steps[] = "\x01\n\t\033[1m\0z\1" "1";
uint32_t module_value(uint32_t v) {
    return v + (uint32_t)(g_steps[0] + g_steps[3] + g_steps[7]) + (uint32_t)sizeof(g_steps) - 7U;
}
