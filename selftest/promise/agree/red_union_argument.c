#include <stdint.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
static uint32_t first(union item item) {
    return item.words[0];
}
uint32_t module_value(uint32_t v) {
    return first((union item){.number = v}) + 33U;
}
