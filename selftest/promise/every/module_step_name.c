#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t step(uint32_t value);
uint32_t step(uint32_t value) { return f(__func__[3] == (char)112 ? 5U : 500U); }
uint32_t near(uint32_t value) { return step(value % 100U); }
