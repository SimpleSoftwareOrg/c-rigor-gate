#include <stdint.h>
extern uint32_t f(uint32_t value);
union number { uint32_t word; uint8_t byte; };
static const union number g_number = {.word = 0x01020304U, .byte = 5U};
uint32_t caller(void) { return f(g_number.word == 5U ? 5U : 6U); }
