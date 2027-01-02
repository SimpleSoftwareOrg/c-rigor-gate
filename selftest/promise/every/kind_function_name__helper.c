#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t first(void) { return (uint32_t)(unsigned char)__func__[0]; }
uint32_t caller(void) { return f(first()); }
uint32_t good(uint32_t value) { return f(value % 100U); }
