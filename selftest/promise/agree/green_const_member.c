#include <stdint.h>
struct state {
    const uint32_t step;
    uint32_t more;
};
static const struct state g_state = {30U, 1U};
static const uint32_t *const g_last = (const uint32_t[1]){1U};
uint32_t module_value(uint32_t v) {
    struct state state = {g_state.more, 0U};
    state.more = v;
    return state.more + state.step + g_state.step + *g_last + 1U;
}
