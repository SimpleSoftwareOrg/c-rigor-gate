#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
static union item make(uint32_t value) {
    return (union item){.number = value};
}
uint32_t module_value(uint32_t v) {
    union item item = make(v);
    return item.words[0] + 33U;
}
