#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t sum = v;
    for (uint32_t turn = 0U; turn < 2U; turn++) {
        uint32_t cell[1];
        if (turn == 0U) {
            cell[0] = 33U;
        }
        sum += turn == 0U ? cell[0] : cell[0] - 33U;
    }
    return sum;
}
