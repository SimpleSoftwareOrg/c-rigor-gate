#include <stdint.h>
union box { uint32_t *cell; uint64_t bits; };
static uint64_t g_hold;
uint32_t f(uint32_t value) {
    union box local;
    local.bits = g_hold;
    *local.cell = 200U;
    return value;
}
void caller(void) {
    uint32_t cell = 1U;
    union box local;
    local.cell = &cell;
    g_hold = local.bits;
    (void)f(1U);
    (void)f(cell);
}
