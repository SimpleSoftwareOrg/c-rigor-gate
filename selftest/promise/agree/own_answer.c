#include <stdint.h>
static uint32_t first(void) {
    enum { ctest_value_0 = 7 };
    return ctest_value_0;
}
static const uint8_t cells[3 + 4] = {1U};
uint32_t module_value(uint32_t v) {
    return v + 25U + first() + cells[0];
}
