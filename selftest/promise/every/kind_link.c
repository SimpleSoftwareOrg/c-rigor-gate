#include <stdint.h>
extern const uint32_t g_step;
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f(g_step); }
