#include <stddef.h>
#include <stdint.h>
struct item {
    uint8_t kind;
    _Alignas(128) struct {
        uint64_t word;
    } parts[2];
};
uint32_t module_value(uint32_t v) {
    return sizeof(struct item) != 256U ? v + 33U : 0U;
}
