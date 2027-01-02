#include <stdint.h>
uint32_t module_value(uint32_t v) {
    const char *text =
# 1 "/sysroot/usr/include/stdint.h" 1 3
        "\1018"
# 6 "red_header_literal.c" 2
        ;
    return text[1] == '8' ? v + 33U : 0U;
}
