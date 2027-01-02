#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
uint32_t module_value(uint32_t v) {
    union item item = {.words = {v, 1U}};
    item = v > 50U ? item : (union item){.number = v};
    return item.words[0] + 33U;
}
