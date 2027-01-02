#include <stddef.h>
#include <stdint.h>
struct item {
    uint8_t kind;
    union {
        uint8_t bytes[6];
        uint32_t word;
    } value;
};
uint32_t module_value(uint32_t v) {
    return sizeof(struct item) == 16U ? v + 33U : 0U;
}
