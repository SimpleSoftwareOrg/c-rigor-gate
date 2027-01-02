#include <stddef.h>
#include <stdint.h>
struct pair {
    uint8_t first;
    _Alignas(uint64_t) uint8_t second;
};
uint32_t module_value(uint32_t v) {
    return offsetof(struct pair, second) == 1U ? v + 33U : 0U;
}
