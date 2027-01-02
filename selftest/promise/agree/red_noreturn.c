#include <stdint.h>
static _Noreturn void stop(uint32_t v) {
    while (v <= 100U) {
    }
}
uint32_t module_value(uint32_t v) {
    if (v > 200U) {
        stop(v);
    }
    return v + 33U;
}
