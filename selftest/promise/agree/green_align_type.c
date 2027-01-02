#include <stddef.h>
#include <stdint.h>
struct wide {
    uint8_t step;
    _Alignas(16) uint8_t last;
};
struct pair {
    uint8_t first;
    _Alignas(uint64_t) uint8_t second;
    _Alignas(struct wide) uint8_t third;
};
static _Alignas(uint32_t) const uint8_t g_step[4] = {33U, 0U, 0U, 0U};
uint32_t module_value(uint32_t v) {
    return offsetof(struct pair, second) == 8U && sizeof(struct pair) == 32U ? v + g_step[0] : 0U;
}
