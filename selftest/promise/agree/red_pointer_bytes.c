#include <stdint.h>
#include <string.h>
uint32_t module_value(uint32_t v) {
    uint64_t bits = 0U;
    uint32_t *cell = &v;
    (void)memcpy(&bits, &cell, sizeof bits);
    return (bits >> 63U) == 0U ? v + 33U : 0U;
}
