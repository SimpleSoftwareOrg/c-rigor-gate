#include <stdint.h>
extern uint32_t f(uint32_t value);
extern uint32_t narrow(uint32_t value);
static uint32_t (*const g_table[2])(uint32_t) = { f, narrow };
void caller(uint32_t index) { (void)g_table[index & 1U](1U); }
