#include <stdint.h>
static const uint8_t g_cells[70] = {[32 + 32] = 1U};
uint32_t module_value(uint32_t v) {
    return v + 32U + g_cells[63U + 1U];
}
