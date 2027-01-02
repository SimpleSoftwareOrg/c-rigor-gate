#include <stdint.h>
struct row {
    uint32_t cells[2];
};
uint32_t module_value(uint32_t v) {
    struct row left = {{0U, 0U}};
    struct row right = {{33U, 2U}};
    struct row third = v > 50U ? (left = right) : right;
    return v + third.cells[0];
}
