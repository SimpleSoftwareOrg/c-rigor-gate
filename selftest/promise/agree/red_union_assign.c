#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
uint32_t module_value(uint32_t v) {
    union item item;
    item = (union item){.number = v};
    return item.number + 33U;
}
