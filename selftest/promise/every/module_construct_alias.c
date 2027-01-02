#include <stdint.h>
int original(uint32_t value) { return (int)value; }
int target(uint32_t value) __attribute__((alias("original")));
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) { return f(value % 100U); }
