#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const uint32_t *kept[2] = {0, 0};
    uint32_t idx = 0U;
again:
    kept[idx] = (const uint32_t[1]){v + 33U * idx};
    idx++;
    if (idx < 2U) {
        goto again;
    }
    return *kept[0] + 33U;
}
