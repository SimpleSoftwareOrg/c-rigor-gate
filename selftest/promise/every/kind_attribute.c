#include <stdint.h>
extern uint32_t f(uint32_t value);
[[gnu::noinline]] uint32_t caller(void) { return f(5U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
