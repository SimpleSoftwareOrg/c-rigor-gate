#include <stdint.h>
uint32_t f(uint32_t value) { volatile uint32_t v = value; return v; }
