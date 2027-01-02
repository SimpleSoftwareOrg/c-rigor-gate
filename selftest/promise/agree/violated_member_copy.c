#include <stdint.h>
#include <string.h>
#include <stdbool.h>
struct state {
    bool set;
    uint8_t other;
};
uint32_t module_value(uint32_t v) {
    struct state state = {true, 2U};
    bool flags[2] = {false, false};
    (void)memcpy(flags, &state.set, sizeof flags);
    return flags[1] ? v + 33U : 0U;
}
