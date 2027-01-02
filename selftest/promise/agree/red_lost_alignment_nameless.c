#include <stddef.h>
#include <stdint.h>
struct item {
    uint64_t kind;
    _Alignas(128) struct {
        uint16_t half;
    };
    uint8_t last;
};
uint32_t module_value(uint32_t v) {
    return offsetof(struct item, last) != 130U ? v + 33U : 0U;
}
