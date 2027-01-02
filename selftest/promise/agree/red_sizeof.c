#include <stdint.h>
uint32_t module_value(uint32_t v) {
    return v + 32U + (uint32_t)(sizeof(v + 1U) / sizeof(uint32_t));
}
