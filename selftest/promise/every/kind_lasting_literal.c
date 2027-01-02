#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t *const g_calls = (uint32_t[1]){5U};
uint32_t caller(void) { return f(g_calls[0]); }
