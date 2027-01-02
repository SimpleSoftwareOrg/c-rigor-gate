#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
struct pair {
    uint32_t kind;
    union item item;
};
uint32_t module_value(uint32_t v) {
    struct pair pair;
    pair = (struct pair){.kind = v, .item = {.number = 33U}};
    return pair.kind + pair.item.words[0];
}
