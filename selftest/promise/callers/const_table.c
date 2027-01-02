#include <stdint.h>
extern uint32_t f(uint32_t value);
static const uint32_t g_numbers[3] = { 1U, 2U, 3U };
void caller(void) { (void)f(g_numbers[1]); }
