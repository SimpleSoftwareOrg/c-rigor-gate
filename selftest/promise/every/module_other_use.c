#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t k(uint32_t value);
uint32_t good(void) { return f(5U); }
uint32_t other(void) { return k(500U); }
