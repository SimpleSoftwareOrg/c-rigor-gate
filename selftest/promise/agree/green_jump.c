#include <stdint.h>
static uint32_t choose(uint32_t v) {
    uint32_t cell[1];
    switch (v) {
        static const uint32_t steps[2] = {1U, 2U};
    case 1U: {
        uint32_t own = steps[0];
        cell[0] = own + 32U;
        break;
    }
    case 2U:
        cell[0] = steps[1] + 31U;
        break;
    default:
        cell[0] = 33U;
        uint32_t last = cell[0];
        return last;
    }
    return cell[0];
}
static uint32_t turns(void) {
    uint32_t count = 0U;
again:
    count++;
    uint32_t cell[2];
    cell[0] = count;
    if (count < 3U) {
        goto again;
    }
    for (uint32_t idx = 0U; idx < 4U; idx++) {
        uint32_t own = idx + cell[0];
        if (own == 5U) {
            goto end;
        }
    }
    cell[0] = 0U;
end:
    return cell[0];
}
uint32_t module_value(uint32_t v) {
    return turns() == 3U ? v + choose(v) : 0U;
}
