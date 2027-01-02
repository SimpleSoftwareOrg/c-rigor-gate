#include <stdint.h>
static uint32_t step(void) {
    typedef uint8_t area_t[sizeof(__PRETTY_FUNCTION__)];
    return (uint32_t)sizeof(area_t);
}
uint32_t module_value(uint32_t v) {
    return v + 28U + step();
}
