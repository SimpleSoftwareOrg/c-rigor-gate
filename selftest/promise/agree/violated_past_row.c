#include <stdint.h>
struct table {
    uint32_t rows[2][2];
    uint32_t rest[2];
};
static uint32_t first(const uint32_t *row) {
    return row[0];
}
uint32_t module_value(uint32_t v) {
    const struct table table = {{{1U, 2U}, {3U, 4U}}, {33U, 6U}};
    return v + first(table.rows[v == 77U ? 2 : 1]) + (v == 77U ? 0U : 30U);
}
