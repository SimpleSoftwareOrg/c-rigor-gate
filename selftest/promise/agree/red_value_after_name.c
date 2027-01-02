#include <stddef.h>
#include <stdint.h>
struct item {
    union {
        uint32_t word;
        uint8_t byte;
    } value;
    uint32_t rest;
};
uint32_t module_value(uint32_t v) {
    struct item item = {.value.word = 33U, 7U};
    return v + item.value.word + item.rest;
}
