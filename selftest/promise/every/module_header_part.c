#include <stdint.h>
extern uint32_t f(uint32_t value);
# 1 "/sysroot/usr/include/stdint.h" 1 3
# 1 "part.h" 1
# 30 "/sysroot/usr/include/stdint.h" 2 3
static uint32_t last(uint32_t value) {
    uint32_t step = value;
    return step++ + step * 0U;
}
static uint32_t held(uint32_t value) {
    volatile uint32_t step = value;
    return step;
}
uint32_t bad(void) { return f(500U); }
# 11 "module_header_part.c" 2
uint32_t caller(void) { return f(last(5U)); }
uint32_t caller_held(void) { return f(held(5U)); }
uint32_t good(void) { return f(5U); }
