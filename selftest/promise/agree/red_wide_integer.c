#include <stdint.h>
uint32_t module_value(uint32_t v) {
    unsigned __int128 wide = v;
    return (uint32_t)wide + 33U;
}
