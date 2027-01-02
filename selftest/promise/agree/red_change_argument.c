#include <stdint.h>
struct row {
    uint32_t cells[2];
};
static uint32_t sum(struct row row) {
    return row.cells[0] + row.cells[1];
}
uint32_t module_value(uint32_t v) {
    struct row left = {{0U, 0U}};
    struct row right = {{v, 33U}};
    return sum(left = right);
}
