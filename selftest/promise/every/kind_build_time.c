#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f(__TIME__[7] == '0' ? 500U : 5U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
