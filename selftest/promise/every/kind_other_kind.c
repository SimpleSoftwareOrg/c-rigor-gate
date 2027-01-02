#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) { return f(({ uint32_t part = value % 100U; part; })); }
uint32_t good(uint32_t value) { return f(value % 100U); }
