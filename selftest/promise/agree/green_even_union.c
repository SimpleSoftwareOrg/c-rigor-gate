#include <stddef.h>
#include <stdint.h>
struct item {
    uint8_t kind;
    union {
        uint8_t bytes[8];
        uint32_t word;
        enum { ITEM_NONE, ITEM_ONE } state;
    } value;
};
uint32_t module_value(uint32_t v) {
    return sizeof(struct item) == 12U && offsetof(struct item, value) == 4U ? v + 33U : 0U;
}
