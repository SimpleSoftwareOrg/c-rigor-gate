#include <stdint.h>
uint32_t module_value(uint32_t v) {
    extern const uint32_t g_step;
    return v + g_step;
}
