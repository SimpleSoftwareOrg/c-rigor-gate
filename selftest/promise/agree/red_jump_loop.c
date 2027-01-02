#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t sum = 33U;
    switch (v) {
    case 1U:
        for (uint32_t idx = 0U; idx < 2U; idx++) {
            sum += 0U;
        case 2U:
            sum += 0U;
        }
        break;
    default:
        break;
    }
    return v + sum;
}
