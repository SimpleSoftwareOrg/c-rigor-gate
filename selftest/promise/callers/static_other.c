#include <stdint.h>
static uint32_t f(uint32_t value) { return value + 2U; }
uint32_t helper(uint32_t value) { return f(value); }
