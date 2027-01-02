#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t bad(uint32_t value) { return value-->f(500U) ? 1U : 0U; }
