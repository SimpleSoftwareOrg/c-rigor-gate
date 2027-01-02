#include <stdint.h>
uint32_t module_value(uint32_t v) {
    switch (v) {
    case 1U:
        return 34U;
        uint32_t cell[1];
    case 2U:
        cell[0] = 33U;
        return v + cell[0];
    default:
        return v + 33U;
    }
}
