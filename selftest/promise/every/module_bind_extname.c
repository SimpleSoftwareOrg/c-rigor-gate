#pragma redefine_extname g f
#include <stdint.h>
extern uint32_t g(uint32_t value);
uint32_t caller(uint32_t value) { return g(value); }
