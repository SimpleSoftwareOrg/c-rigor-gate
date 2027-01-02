#include <stdint.h>
extern uint32_t f(uint32_t value);
struct state { const uint32_t step; uint32_t calls; };
static struct state g_state = {5U, 0U};
uint32_t caller(void) { g_state.calls = 1U; return f(g_state.step); }
uint32_t good(uint32_t value) { return f(value % 100U); }
