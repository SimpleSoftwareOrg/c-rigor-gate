#include <stdint.h>
static const char g_steps[] = "!\0011";
uint32_t module_value(uint32_t v) {
    return v + 30U + (uint32_t)sizeof(g_steps);
}
