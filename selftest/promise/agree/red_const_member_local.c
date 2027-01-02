#include <stdint.h>
uint32_t module_value(uint32_t v) {
    static struct {
        uint32_t (*const unused)(uint32_t);
        uint32_t calls;
    } state[2];
    uint32_t calls = state[1].calls;
    state[1].calls = 1U;
    return v + 33U + calls;
}
