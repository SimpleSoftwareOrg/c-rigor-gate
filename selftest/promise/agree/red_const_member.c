#include <stdint.h>
struct state {
    const uint32_t step;
    uint32_t calls;
};
static struct state g_state = {33U, 0U};
uint32_t module_value(uint32_t v) {
    uint32_t calls = g_state.calls;
    g_state.calls = 1U;
    return v + g_state.step + calls;
}
