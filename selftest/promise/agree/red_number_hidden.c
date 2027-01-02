#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const uint32_t *cells = (const struct { uint32_t cells[2]; }){{1U, 2U}}.cells;
    return v + 32U + cells[0];
}
