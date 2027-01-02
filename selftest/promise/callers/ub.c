#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t table[4];
void caller(uint32_t index) { (void)f(1U);
 table[index] = 7U;
 (void)f(2U);
 (void)f(3U); }
