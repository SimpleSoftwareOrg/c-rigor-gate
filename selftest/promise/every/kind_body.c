#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f(5U); }
