#include <stdint.h>
uint32_t module_value(uint32_t v) {
    uint32_t turn = 0U;
    {
        uint32_t cell[1];
        cell[0] = 33U;
    again:
        cell[0] = 33U;
        if (turn > 0U) {
            return v + cell[0];
        }
    }
    turn++;
    goto again;
}
