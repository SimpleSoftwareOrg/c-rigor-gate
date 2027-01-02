#include <stdint.h>
struct row {
    uint32_t cells[2];
};
static struct row make(uint32_t value) {
    struct row row = {{value, 33U}};
    return row;
}
uint32_t module_value(uint32_t v) {
    return make(v).cells[0] + 33U;
}
