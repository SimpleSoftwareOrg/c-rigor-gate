#include <stdint.h>
# 1 "/sysroot/usr/include/stdint.h" 1 3
# 1 "part.h" 1
# 30 "/sysroot/usr/include/stdint.h" 2 3
static uint32_t last(void) {
    const char *text = "\1018";
    return (uint32_t)text[1];
}
# 11 "red_header_part.c" 2
uint32_t module_value(uint32_t v) {
    return last() == '8' ? v + 33U : 0U;
}
