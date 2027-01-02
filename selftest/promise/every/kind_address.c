#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { uint32_t cell = 5U; return f(((uintptr_t)&cell >> 63U) == 0U ? cell : 500U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
