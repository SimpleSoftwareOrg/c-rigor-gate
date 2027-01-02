#include <stdint.h>
#define WIDEN(x) ((x) + 33U)
uint32_t module_value(uint32_t v) {
    return WIDEN(v);
}
