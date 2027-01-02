#include <stdint.h>
#include <stdbool.h>
uint32_t module_value(uint32_t v) {
    uint8_t byte = 2U;
    const bool *set = (const bool *)&byte;
    return v + 32U + (uint32_t)*set;
}
