#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { static const union { double number; uint64_t bits; } none = {0.0 / 0.0}; return f((none.bits >> 63U) == 1U ? 5U : 6U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
