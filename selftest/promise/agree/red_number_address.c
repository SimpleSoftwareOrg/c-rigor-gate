#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const uint32_t *cell = (const uint32_t *)(uintptr_t)v;
    return cell != (void *)0 ? v + 33U : 33U;
}
