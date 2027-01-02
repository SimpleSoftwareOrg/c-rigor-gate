#include <stdint.h>
static uint32_t first(const uint32_t cells[static 2]) {
    return cells[0];
}
uint32_t module_value(uint32_t v) {
    uint32_t cells[2] = {33U, 0U};
    return v + first(cells);
}
