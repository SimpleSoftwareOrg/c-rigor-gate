#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { uint32_t cells<:1:> = {5U}; return f(cells[0]); }
uint32_t good(uint32_t value) { return f(value % 100U); }
