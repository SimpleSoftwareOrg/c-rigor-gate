#include <stdint.h>
union item {
    uint8_t byte;
    uint32_t word;
};
static union item keep(union item item, uint8_t byte) {
    item.byte = byte;
    return item;
}
uint32_t module_value(uint32_t v) {
    union item item = {.word = 0x21000000U};
    item = keep(item, (uint8_t)v);
    return (item.word >> 24U) + (item.word & 0xFFU);
}
