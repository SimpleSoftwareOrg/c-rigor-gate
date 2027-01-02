#include <stdint.h>
static uint64_t g_hold[1];
uint32_t f(uint32_t value) { uint32_t **where = (uint32_t **)(void *)g_hold; **where = 200U; return value; }
void caller(void) { uint32_t cell = 1U; uint32_t **where = (uint32_t **)(void *)g_hold; *where = &cell; (void)f(1U);
 (void)f(cell); }
