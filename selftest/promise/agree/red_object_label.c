#include <stdint.h>
static const uint32_t top = 101U;
uint32_t module_value(uint32_t v) {
    switch (v) {
    case top:
        return 0U;
    default:
        return v + 33U;
    }
}
