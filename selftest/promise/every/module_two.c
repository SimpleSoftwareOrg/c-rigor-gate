#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t good(void) { return f(5U); }
uint32_t bad(void) { return f(500U); }
