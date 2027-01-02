#include <stdint.h>
struct row {
    uint32_t cells[2];
};
uint32_t module_value(uint32_t v) {
    struct row left = {{33U, 1U}};
    struct row right = {{33U, 2U}};
    return v + (v > 50U ? left : right).cells[0];
}
