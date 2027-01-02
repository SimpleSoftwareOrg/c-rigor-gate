#include <stdint.h>
extern uint32_t f(uint32_t value);
static const uint32_t g_step = 5U;
uint32_t caller(void) { uint32_t *step = (uint32_t *)&g_step; return f(*step); }
uint32_t good(uint32_t value) { return f(value % 100U); }
