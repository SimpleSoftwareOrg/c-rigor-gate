#include <stdint.h>
#include <string.h>
uint32_t module_value(uint32_t v) {
    unsigned char left[2] = {(unsigned char)(v + 100U), 1U};
    unsigned char right[2] = {1U, 1U};
    return memcmp(left, right, 2U) == (int)v + 99 ? v + 33U : 0U;
}
