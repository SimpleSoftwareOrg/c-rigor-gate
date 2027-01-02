#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint8_t value) { return f((uint32_t)_Alignof(value + 1U)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
