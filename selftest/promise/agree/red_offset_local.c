#include <stddef.h>
#include <stdint.h>
struct row {
    uint8_t first;
    uint32_t second;
};
uint32_t module_value(uint32_t v) {
    struct row {
        uint32_t first[7];
        uint32_t second;
    };
    return v + 5U + (uint32_t)offsetof(struct row, second);
}
