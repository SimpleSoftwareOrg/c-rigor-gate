#include <stdint.h>
#include <stdbool.h>
union cell {
    uint8_t byte;
    bool set;
};
uint32_t module_value(uint32_t v) {
    union cell cell;
    cell.byte = 2U;
    return v + 32U + (uint32_t)cell.set;
}
