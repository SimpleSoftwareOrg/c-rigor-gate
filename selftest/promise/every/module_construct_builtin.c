#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t pop(uint32_t value) { uint32_t n = (uint32_t)__builtin_popcount(value); return f(n % 100U); }
uint32_t plain(uint32_t value) { return f(value % 100U); }
