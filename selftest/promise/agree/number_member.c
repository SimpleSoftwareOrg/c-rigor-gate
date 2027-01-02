#include <stdint.h>
struct part {
    uint32_t cells[16];
    uint8_t last;
};
uint32_t module_value(uint32_t v) {
    const struct part part = {{1U}, 2U};
    return v + 31U + part.last;
}
