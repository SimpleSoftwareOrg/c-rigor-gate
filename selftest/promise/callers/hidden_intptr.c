#include <stdint.h>
static uintptr_t g_hold;
uint32_t f(uint32_t value) { *(uint32_t *)g_hold = 200U; return value; }
void caller(void) {
    uint32_t cell = 1U;
    g_hold = (uintptr_t)&cell;
    (void)f(1U);
    (void)f(cell);
}
