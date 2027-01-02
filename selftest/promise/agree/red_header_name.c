#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
# 1 "red_header_name.c" 1 3
static int64_t wide(enum tone t) {
    return t;
}
# 7 "red_header_name.c" 2
uint32_t module_value(uint32_t v) {
    return wide((enum tone)((int32_t)v - 101)) < 0 ? v + 33U : 0U;
}
