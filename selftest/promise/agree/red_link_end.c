#include <stdint.h>
extern void stop(uint32_t v);
uint32_t module_value(uint32_t v) {
    if (v > 100U) {
        stop(v);
    }
    return v + 33U;
}
