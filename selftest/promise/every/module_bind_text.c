#include <stdint.h>
extern uint32_t g(uint32_t value);
__asm__(".globl g\n.set g, f\n");
uint32_t caller(uint32_t value) { return g(value); }
