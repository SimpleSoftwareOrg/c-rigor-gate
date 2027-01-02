#include <stdint.h>
typedef uint32_t (*step_t)(uint32_t value);
static uint32_t cell(const uint32_t rows[2][3], uint32_t row) {
    return rows[row][2];
}
static const uint32_t (*second(const uint32_t (*rows)[3]))[3] {
    return rows + 1;
}
static uint32_t same(uint32_t value) {
    return value;
}
static uint32_t pick(step_t step, step_t other, uint32_t value) {
    return step == other ? value : 0U;
}
uint32_t module_value(uint32_t v) {
    const uint32_t rows[2][3] = {{1U, 2U, 3U}, {4U, 5U, 30U}};
    return pick(same, same, v) + cell(rows, 0U) + (*second(rows))[2];
}
