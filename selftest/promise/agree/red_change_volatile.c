#include <stdint.h>
uint32_t module_value(uint32_t v) {
    volatile uint32_t count = 33U;
    return v + count++;
}
