#include <stdint.h>
uint32_t module_value(uint32_t v) {
    return v + 29U + (uint32_t)_Alignof(uint32_t);
}
