#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t step(uint32_t value);
uint32_t step(uint32_t value) { return f(value); }
uint32_t near(uint32_t value) { return step(value % 100U); }
uint32_t far(uint32_t value) { return step(value % 1000U); }
