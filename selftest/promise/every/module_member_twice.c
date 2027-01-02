#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t pair(uint32_t left, uint32_t right);
uint32_t pair(uint32_t left, uint32_t right) { return left == right ? f(right) : 0U; }
uint32_t near(uint32_t value) { return pair(value % 100U, 100U); }
