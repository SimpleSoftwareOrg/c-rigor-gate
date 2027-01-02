#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint8_t cells[4] = {33U, 1U, 2U, 3U};
    uint32_t at = 0U;
    cells[at] = (uint8_t)at++;
    return v + cells[0];
}
