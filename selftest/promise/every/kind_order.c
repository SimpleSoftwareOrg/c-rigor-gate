#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) { uint32_t kept = value % 10U; return f(kept++ + kept); }
uint32_t good(uint32_t value) { return f(value % 100U); }
