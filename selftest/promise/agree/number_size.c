#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint8_t cells[32 + 32] = {1U};
    return v + 32U + cells[0];
}
