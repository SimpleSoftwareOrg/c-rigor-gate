#include <stdint.h>
[[gnu::weakref("f")]] static uint32_t g(uint32_t value);
uint32_t caller(uint32_t value) { return g(value); }
