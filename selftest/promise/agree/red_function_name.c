#include <stdint.h>
static uint32_t step(void) {
    return __PRETTY_FUNCTION__[0] == 's' ? 33U : 34U;
}
uint32_t module_value(uint32_t v) {
    return v + step();
}
