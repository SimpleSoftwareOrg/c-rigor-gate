#include <stddef.h>
#include <stdint.h>
union item {
    uint32_t words[2];
    uint32_t word;
};
static const union item g_item = {{33U}};
static const struct {
    uint32_t kind;
    union item item;
} g_empty = {.kind = 1U};
uint32_t module_value(uint32_t v) {
    return v + g_item.words[0] + g_item.words[1] + g_empty.item.words[1];
}
