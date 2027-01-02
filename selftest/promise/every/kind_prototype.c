#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t step();
uint32_t caller(void) { return f(step(5U)); }
static uint32_t step(uint32_t value) { return value; }
uint32_t good(uint32_t value) { return f(value % 100U); }
