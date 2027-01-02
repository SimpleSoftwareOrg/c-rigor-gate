#include <stdint.h>
#include <string.h>
static unsigned char g_hold[8];
uint32_t f(uint32_t value) {
    uint32_t *cell;
    memcpy(&cell, g_hold, sizeof cell);
    *cell = 200U;
    return value;
}
void caller(void) {
    uint32_t cell = 1U;
    uint32_t *where = &cell;
    memcpy(g_hold, &where, sizeof where);
    (void)f(1U);
    (void)f(cell);
}
