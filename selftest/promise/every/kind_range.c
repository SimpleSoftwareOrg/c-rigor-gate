#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { static const uint8_t steps[5] = {[1 ... 3] = 5U, 4U}; return f(steps[3]); }
uint32_t good(uint32_t value) { return f(value % 100U); }
