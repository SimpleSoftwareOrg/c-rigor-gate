#include <stddef.h>
#include <stdint.h>
struct row {
    uint8_t cells[4];
};
uint32_t module_value(uint32_t v) {
    return v + 33U + (uint32_t)offsetof(struct row, cells[v & 0U]);
}
