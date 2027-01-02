#include <stddef.h>
#include <stdint.h>
struct item {
    union {
        struct {
            uint32_t first;
            uint32_t second;
        } pair;
        uint64_t word;
    } value;
    uint32_t rest;
};
uint32_t module_value(uint32_t v) {
    struct item item = {{20U, 7U}, 13U};
    return v + item.value.pair.first + item.value.pair.second + item.rest;
}
