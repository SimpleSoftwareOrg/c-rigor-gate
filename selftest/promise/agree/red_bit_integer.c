#include <stdint.h>
uint32_t module_value(uint32_t v) {
    _BitInt(40) wide = (_BitInt(40))v;
    return (uint32_t)wide + 33U;
}
