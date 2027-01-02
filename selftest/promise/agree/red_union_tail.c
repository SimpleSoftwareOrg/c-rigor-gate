#include <stddef.h>
#include <stdint.h>
union item {
    float number;
    uint32_t words[2];
};
static const union item g_item = {1.0F};
uint32_t module_value(uint32_t v) {
    return v + 33U + g_item.words[1];
}
