#include <stdint.h>
struct pair {
    uint8_t first;
    _Alignas(16) _Alignas(uint32_t) uint8_t second;
};
uint32_t module_value(uint32_t v) {
    return sizeof(struct pair) == 32U ? v + 33U : 0U;
}
