#include <stdint.h>
# 1 "/sysroot/usr/include/stdint.h" 1 3
static uint32_t add(uint32_t left, uint32_t right) {
    return left + right;
}
# 7 "green_header_text.c" 2
uint32_t module_value(uint32_t v) {
    return add(v, 33U);
}
