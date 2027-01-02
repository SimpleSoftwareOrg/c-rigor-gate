#include <stdint.h>
extern uint32_t f(uint32_t value);
struct bits { uint32_t low : 9; };
uint32_t caller(uint32_t value) { return f(value % 100U); }
