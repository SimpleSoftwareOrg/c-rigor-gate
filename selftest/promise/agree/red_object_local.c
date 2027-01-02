#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const uint32_t count = 2U;
    uint32_t cells[count];
    cells[1] = 33U;
    return v + cells[1];
}
