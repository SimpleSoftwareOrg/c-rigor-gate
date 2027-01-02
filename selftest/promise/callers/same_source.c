#include <stdint.h>
uint32_t f(uint32_t value) { return value + 1U; }
void caller(void) { (void)f(10U); }
