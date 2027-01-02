#include <stdint.h>
const uint32_t module_top = 3U;
uint32_t module_more(uint32_t value) {
    return value > 50U ? 1U : 33U;
}
uint32_t module_value(uint32_t v) {
    return v + module_more(v);
}
