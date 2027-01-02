#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t cells[2] = {33U, 0U};
    const uint32_t *at = cells;
    return v + *at++;
}
