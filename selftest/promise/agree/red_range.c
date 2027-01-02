#include <stdint.h>
static const uint8_t g_steps[5] = {[1 ... 3] = 33U, 44U};
uint32_t module_value(uint32_t v) {
    return v + g_steps[3];
}
