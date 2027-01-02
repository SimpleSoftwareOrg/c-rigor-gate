#include <stdint.h>
#pragma gate two_readings 0000000000000000000000000000000000000000000000000000000000000000
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f(5U); }
