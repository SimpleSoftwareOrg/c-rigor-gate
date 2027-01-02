#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t (*const table[1])(uint32_t) = { f };
uint32_t idle(uint32_t value) { return value; }
