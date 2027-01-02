#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(uint32_t seed) { uint32_t mixed = seed * 31U + 7U; (void)f(mixed % 100U); }
