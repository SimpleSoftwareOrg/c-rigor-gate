#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const uint32_t *kept[2] = {0, 0};
    for (uint32_t idx = 0U; idx < 2U;
         kept[idx] = (const uint32_t[1]){v + 33U * idx}, idx++) {
    }
    return *kept[0] + 33U;
}
