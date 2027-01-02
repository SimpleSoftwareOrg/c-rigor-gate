#include <stddef.h>
#include <stdint.h>
union item {
    uint32_t word;
    uint8_t byte;
};
uint32_t module_value(uint32_t v) {
    union item items[2] = {[0].word = 33U, {7U}};
    return v + items[0].word + items[1].word;
}
