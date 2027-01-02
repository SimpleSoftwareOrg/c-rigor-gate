#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t first(uint32_t value) { return f(value % 100U); }
uint32_t second(uint32_t value) { return f(value % 50U); }
