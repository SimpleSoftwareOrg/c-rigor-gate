#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
uint32_t module_value(uint32_t v) {
    union item items[2] = {{.words = {v, 1U}}, {.number = 33U}};
    return items[0].words[0] + items[1].words[0];
}
