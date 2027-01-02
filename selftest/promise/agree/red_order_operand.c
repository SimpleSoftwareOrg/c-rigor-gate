#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t left = v;
    return left++ + 33U + left--;
}
