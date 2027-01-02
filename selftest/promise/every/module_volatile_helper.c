#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t helper(uint32_t value) { volatile uint32_t v = value; return v; }
uint32_t caller(uint32_t value) { return f(helper(value) % 100U); }
uint32_t other(uint32_t value) { return f(value % 100U); }
