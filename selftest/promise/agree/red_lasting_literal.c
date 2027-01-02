#include <stdint.h>
static uint32_t *const g_calls = (uint32_t[2]){0U, 0U};
uint32_t module_value(uint32_t v) {
    uint32_t calls = g_calls[1];
    g_calls[1] = 1U;
    return v + 33U + calls;
}
