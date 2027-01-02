#include <stdint.h>
uint32_t module_value(uint32_t v) {
    switch ((int)(v + 200U)) {
    case 32 + 32:
        return 0U;
    default:
        return v + 33U;
    }
}
