#include <stdint.h>
extern uint32_t f(uint32_t value);
struct state { const uint32_t step; uint32_t calls; };
static struct state g_state = {5U, 0U};
static struct state *const g_states[] = {&g_state};
uint32_t caller(void) { g_states[0]->calls = 1U; return f(g_states[0]->step); }
