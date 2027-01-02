#include <stdint.h>
#include <stdbool.h>
#include <string.h>
uint32_t module_value(uint32_t v) {
    bool set = false;
    unsigned char byte = 2U;
    (void)memcpy(&set, &byte, 1U);
    return v + 32U + (uint32_t)set;
}
