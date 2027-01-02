#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t step(uint32_t value);
uint32_t settle(uint32_t value);
static uint32_t g_state = 500U;
uint32_t settle(uint32_t value) { g_state = 5U; return value; }
uint32_t step(uint32_t value) { return f(g_state) + value; }
uint32_t near(uint32_t value) { return step(value % 100U); }
