#include <stdint.h>
struct part {
    uint32_t cells[16];
};
uint32_t module_value(uint32_t v) {
    const struct part part = {{1U}};
    return v + 32U + part.cells[0];
}
