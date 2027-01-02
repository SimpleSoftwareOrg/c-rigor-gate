#include <stdint.h>
struct row {
    uint16_t count;
    uint8_t cells[4];
};
static uint32_t take(uint32_t value) {
    return value;
}
static uint32_t small(uint8_t start) {
    uint8_t count = start;
    uint32_t before = count++;
    uint32_t after = ++count;
    uint32_t down = count--;
    uint32_t lower = --count;
    return before == start && after == start + 2U && down == after && lower == before ? count : 200U;
}
static uint32_t negative(void) {
    int8_t count = -128;
    int first = count++;
    int second = ++count;
    return first == -128 && second == -126 && count-- == -126 && --count == -128 ? 0U : 200U;
}
static uint32_t copy(const uint8_t from[4], uint8_t to[4]) {
    uint32_t left = 0U;
    uint32_t right = 0U;
    while (right < 3U) {
        to[left++] = from[right++];
    }
    return left;
}
static uint32_t members(void) {
    struct row row = {65534U, {1U, 2U, 4U, 8U}};
    struct row other = {0U, {0U, 0U, 0U, 0U}};
    uint32_t at = 1U;
    uint32_t last = ++row.count;
    uint32_t cell = row.cells[at]++;
    uint32_t sum = copy(row.cells, other.cells);
    sum += take(other.cells[1]--);
    sum += take(--other.cells[2]);
    return last == 65535U && cell == 2U && other.cells[1] == 2U ? sum : 200U;
}
uint32_t module_value(uint32_t v) {
    uint32_t count = 5U;
    uint32_t more = 0U;
    while (--count > 0U) {
        more += count--;
    }
    return v + small(18U) + negative() + members() + more;
}
