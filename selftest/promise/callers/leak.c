#include <stdint.h>
static uint32_t *g_cell;
uint32_t f(uint32_t value) { *g_cell = 200U; return value; }
void caller(void) { uint32_t cell = 1U; g_cell = &cell; (void)f(1U);
 (void)f(cell); }
