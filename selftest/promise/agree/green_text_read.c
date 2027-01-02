#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const char *place = &"xyz"[v % 3U];
    uint32_t more = (uint32_t)(*"!" + "xyz"[1] - *("xyz" + 1));
    return *place >= 'x' ? v + more : 0U;
}
