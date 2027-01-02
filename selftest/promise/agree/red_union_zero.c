#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
uint32_t module_value(uint32_t v) {
    union item item;
    item = (union item){0};
    return v + item.words[1] + 33U;
}
