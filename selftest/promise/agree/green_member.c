#include <stdint.h>
#include <stdbool.h>
struct state {
    bool set;
    uint8_t other;
};
static void put(bool *flag, uint8_t *other) {
    *flag = true;
    *other = 32U;
}
uint32_t module_value(uint32_t v) {
    struct state state = {false, 0U};
    put(&state.set, &state.other);
    return v + (uint32_t)state.set + state.other;
}
