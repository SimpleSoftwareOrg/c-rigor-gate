#include <stdint.h>
uint32_t module_value(uint32_t v) {
    if (v > 50U) {
        goto end;
    }
    uint32_t cell[1];
    cell[0] = v;
    if (cell[0] > 50U) {
        return 0U;
    }
end:
    return v + 33U;
}
