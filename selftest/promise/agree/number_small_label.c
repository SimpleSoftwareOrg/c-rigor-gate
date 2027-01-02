#include <stdint.h>
uint32_t module_value(uint32_t v) {
    switch ((uint8_t)(v + 100U)) {
    case 32 + 32:
        return 0U;
    default:
        return v + 33U;
    }
}
