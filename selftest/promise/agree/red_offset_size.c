#include <stddef.h>
#include <stdint.h>
uint32_t module_value(uint32_t v) {
    struct row {
        uint8_t first;
        uint32_t second;
    };
    uint8_t room[offsetof(struct row, second)] = {0U};
    return v + 29U + (uint32_t)sizeof room;
}
