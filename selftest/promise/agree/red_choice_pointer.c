#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t count = 33U;
    uint8_t small = 0U;
    const void *at = v > 200U ? (const void *)&small : &count;
    return v + *(const uint32_t *)at;
}
