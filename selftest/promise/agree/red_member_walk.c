#include <stdint.h>
#include <stdbool.h>
struct state {
    bool set;
    uint8_t other;
};
static uint32_t count(const bool *flags, uint32_t size) {
    uint32_t sum = 0U;
    for (uint32_t idx = 0U; idx < size; idx++) {
        sum += (uint32_t)flags[idx];
    }
    return sum;
}
uint32_t module_value(uint32_t v) {
    struct state state = {true, 2U};
    return v + 31U + count(&state.set, 2U);
}
