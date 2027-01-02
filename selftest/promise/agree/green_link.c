#include <stdint.h>
extern const uint32_t g_step;
uint32_t module_value(uint32_t v) {
    return v + g_step;
}
