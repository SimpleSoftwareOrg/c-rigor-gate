#include <stdint.h>
struct row {
    uint32_t cells[2];
};
uint32_t module_value(uint32_t v) {
    struct row left = {{0U, 0U}};
    struct row right = {{v, 33U}};
    const uint32_t *cells = (left = right).cells;
    return cells[0] + cells[1];
}
