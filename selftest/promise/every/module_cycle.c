#include <stdint.h>
uint32_t step(uint32_t value);
uint32_t pair(uint32_t left, uint32_t right);
#ifndef CYCLE_MORE
#define CYCLE_MORE 0U
#endif
uint32_t step(uint32_t value) { return value == 0U ? 0U : pair(value - 1U, value); }
uint32_t pair(uint32_t left, uint32_t right) { return left == right ? left : step(left + CYCLE_MORE); }
