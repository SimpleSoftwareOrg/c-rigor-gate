#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { struct { uint32_t low : 9; } bits = {5U}; return f(bits.low); }
uint32_t good(uint32_t value) { return f(value % 100U); }
