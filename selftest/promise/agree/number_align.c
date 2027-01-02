#include <stdint.h>
uint32_t module_value(uint32_t v) {
    _Alignas(32 + 32) uint32_t cell = 1U;
    return v + 32U + cell;
}
