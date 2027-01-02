#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f((uint32_t)sizeof(__PRETTY_FUNCTION__) * 10U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
