#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t cell = 33U;
    return ((uintptr_t)&cell >> 63U) == 0U ? v + cell : 0U;
}
