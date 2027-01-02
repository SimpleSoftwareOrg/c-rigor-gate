#include <stddef.h>
#include <stdint.h>
union item {
    uint32_t words[2];
};
uint32_t module_value(uint32_t v) {
    union item item = {33U, 7U};
    return v + item.words[0] + item.words[1];
}
