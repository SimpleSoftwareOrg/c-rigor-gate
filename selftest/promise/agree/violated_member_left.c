#include <stdint.h>
struct pair {
    uint32_t left;
    uint32_t right;
};
static struct pair make(uint32_t value) {
    struct pair pair;
    pair.left = value;
    return pair;
}
uint32_t module_value(uint32_t v) {
    struct pair pair = make(v);
    return pair.left + 33U + pair.right;
}
