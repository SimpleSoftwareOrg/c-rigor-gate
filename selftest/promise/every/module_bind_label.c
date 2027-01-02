#include <stdint.h>
extern uint32_t g(uint32_t value) __asm__("f");
uint32_t caller(uint32_t value) { return g(value); }
