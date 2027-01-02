#include <stdint.h>
#define WIDEN(x) _Generic((x), uint32_t: (x) + 33U, default: (x))
uint32_t module_value(uint32_t v) {
    return WIDEN(v);
}
