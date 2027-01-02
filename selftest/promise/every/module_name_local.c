#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t local(uint32_t value) { uint32_t f = value; return f + 1U; }
