#include <stdint.h>
uint32_t f(uint32_t value);
#define TWICE(v) do { f(v); f((v) % 50U); } while (0)
uint32_t one(uint32_t v) { TWICE(v); while (f(v % 9U) > 200U) { v++; } return v ? f(1U) : f(2U); } uint32_t two(uint32_t v) { return f(v) + f(3U); }
