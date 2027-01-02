#include <stdint.h>
union item {
    struct {
        uint8_t left;
        uint8_t right;
    } bytes;
    uint32_t word;
};
uint32_t module_value(uint32_t v) {
    union item item;
    item = (union item){.bytes = {.left = 33U, .right = 0U}};
    return v + item.bytes.left;
}
