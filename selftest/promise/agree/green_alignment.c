#include <stddef.h>
#include <stdint.h>
typedef const uint8_t *place_t;
struct part {
    uint64_t word;
};
struct item {
    uint8_t kind;
    _Alignas(32) place_t place;
    _Alignas(128) struct part parts[2];
    _Alignas(16) uint8_t bytes[2 * 8];
};
uint32_t module_value(uint32_t v) {
    return offsetof(struct item, place) == 32U && offsetof(struct item, parts) == 128U && sizeof(struct item) == 256U ? v + 33U : 0U;
}
