#include <stdint.h>
#include <stdbool.h>
extern uint32_t f(uint32_t value);
struct state { bool set; uint8_t other; };
static uint32_t count(const bool *flags, uint32_t size) { uint32_t sum = 0U; for (uint32_t at = 0U; at < size; at++) { sum += (uint32_t)flags[at]; } return sum; }
uint32_t caller(void) { struct state state = {true, 2U}; return f(count(&state.set, 2U)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
