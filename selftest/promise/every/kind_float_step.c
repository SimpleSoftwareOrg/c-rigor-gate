#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { double sum = 4.0; sum++; return f((uint32_t)sum); }
uint32_t good(uint32_t value) { return f(value % 100U); }
