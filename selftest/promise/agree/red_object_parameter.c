#include <stdint.h>
static uint32_t last(uint32_t count, const uint32_t cells[count]) {
    return cells[count - 1U];
}
uint32_t module_value(uint32_t v) {
    const uint32_t cells[2] = {1U, 33U};
    return v + last(2U, cells);
}
