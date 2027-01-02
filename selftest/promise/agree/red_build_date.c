#include <stdint.h>
uint32_t module_value(uint32_t v) {
    return v + ("Jan  2 2027"[10] == '7' ? 33U : 34U);
}
