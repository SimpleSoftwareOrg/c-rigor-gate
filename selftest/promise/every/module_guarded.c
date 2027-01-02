#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) { uint32_t got = 0U; if (value < 100U) { got = f(value); } volatile uint32_t seen = got; return seen; }
