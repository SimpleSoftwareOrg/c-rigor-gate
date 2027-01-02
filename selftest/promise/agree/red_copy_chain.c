#include <stdint.h>
struct pair {
    uint32_t left;
    uint32_t right;
};
static void both(struct pair *first, struct pair *second, const struct pair *from) {
    *first = *second = *from;
}
uint32_t module_value(uint32_t v) {
    struct pair pairs[3] = {{v, 33U}, {0U, 0U}, {0U, 0U}};
    both(&pairs[1], &pairs[2], &pairs[0]);
    return pairs[1].left + pairs[2].right;
}
