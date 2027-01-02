#include <stdint.h>
extern uint32_t f(uint32_t value);
const uint32_t f_top = 100U;
uint32_t caller(void) { return f(5U); }
