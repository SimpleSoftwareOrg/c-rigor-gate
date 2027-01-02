#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t table[4];
uint32_t good_caller(void) { return f(1U); }
uint32_t fault_caller(uint32_t index) { table[index] = 7U; return f(1U); }
