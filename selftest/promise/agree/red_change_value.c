#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t first;
    uint32_t second = first = v;
    return first - second + v + 33U;
}
