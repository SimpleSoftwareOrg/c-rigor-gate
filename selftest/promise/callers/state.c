#include <stdint.h>
static uint32_t g_state = 0U;
uint32_t f(uint32_t value) { g_state = 200U; return value; }
void caller(void) { g_state = 5U; (void)f(1U); (void)f(g_state); }
