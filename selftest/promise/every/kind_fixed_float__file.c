#include <stdint.h>
extern uint32_t f(uint32_t value);
static const union { double number; uint64_t bits; } g_none = {0.0 / 0.0};
uint32_t caller(void) { return f((g_none.bits >> 63U) == 1U ? 5U : 6U); }
