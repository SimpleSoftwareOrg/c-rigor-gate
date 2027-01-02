#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t with_construct(uint32_t value) { volatile uint32_t v = value; return f(v % 100U); } uint32_t clean(uint32_t value) { return f(value % 100U); }
