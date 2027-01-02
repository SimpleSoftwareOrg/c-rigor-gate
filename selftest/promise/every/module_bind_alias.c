#include <stdint.h>
static uint32_t g(uint32_t value) __attribute__((weakref("f")));
uint32_t caller(uint32_t value) { return g(value); }
