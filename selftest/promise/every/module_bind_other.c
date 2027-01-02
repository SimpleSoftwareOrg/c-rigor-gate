#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t labelled(void) { extern uint32_t g(uint32_t value) __asm__("h"); return g(500U); }
uint32_t caller(uint32_t value) { return f(value % 100U); }
