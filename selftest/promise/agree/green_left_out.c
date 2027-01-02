#include <stdint.h>
#include <string.h>
union item {
    uint32_t number;
    uint32_t words[2];
};
struct pair {
    uint32_t kind;
    union item item;
    uint16_t cells[3];
    char text[6];
};
static uint32_t tail(const struct pair *pair) {
    return pair->item.words[0] + pair->item.words[1] + pair->cells[1] + pair->cells[2] + (uint32_t)pair->text[3] + (uint32_t)pair->text[5];
}
uint32_t module_value(uint32_t v) {
    struct pair pair;
    memset(&pair.cells, 1, sizeof pair.cells);
    pair = (struct pair){.kind = v, .cells = {1U}, .text = "ab"};
    uint32_t sum = tail(&pair);
    struct pair pairs[2] = {[1] = {.kind = 33U}};
    sum += tail(&pairs[0]) + tail(&pairs[1]) + pairs[0].kind;
    sum += tail(&(const struct pair){.item = {.words = {0U, 0U}}});
    return pair.kind + pairs[1].kind + sum;
}
