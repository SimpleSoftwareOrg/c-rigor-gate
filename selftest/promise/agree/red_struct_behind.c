#include <stdint.h>
struct part {
    struct {
        uint8_t mark;
        uint32_t cell;
    } *inner;
};
uint32_t module_value(uint32_t v) {
    const struct part part = {0};
    return v + 25U + (uint32_t)sizeof(*part.inner);
}
