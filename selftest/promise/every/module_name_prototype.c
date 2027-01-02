#include <stdint.h>
uint32_t f(uint32_t value);
extern uint32_t f(uint32_t value);
uint32_t idle(uint32_t value) { return value + 1U; }
