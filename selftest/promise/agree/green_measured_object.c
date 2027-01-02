#include <stdint.h>
struct part {
    uint32_t count;
    uint8_t cells[5];
};
enum { STEPS = 3 };
static const uint32_t rows[4] = {1U, 2U, 3U, 4U};
static const uint8_t marks[sizeof(rows) / sizeof(rows[0]) + 1U] = {7U};
uint32_t module_value(uint32_t v) {
    const struct part count = {20U, {0U}};
    uint8_t cells[sizeof(count.cells) + STEPS] = {1U};
    uint32_t sum = v + count.count + marks[0] + cells[0];
    return sum + (uint32_t)sizeof(marks);
}
