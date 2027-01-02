#include <stddef.h>
#include <stdint.h>
struct item {
    uint8_t kind;
    _Alignas(32) const uint8_t *place;
};
uint32_t module_value(uint32_t v) {
    return sizeof(struct item) == 16U ? v + 33U : 0U;
}
