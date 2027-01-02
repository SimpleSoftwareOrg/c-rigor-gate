#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t count = 33U;
    uint32_t *at = &count;
    return v + (*at)++;
}
