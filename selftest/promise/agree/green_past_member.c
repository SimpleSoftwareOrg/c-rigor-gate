#include <stdint.h>
struct pair {
    uint32_t left;
    uint32_t right;
};
uint32_t module_value(uint32_t v) {
    const struct pair pairs[2] = {{1U, 2U}, {3U, 31U}};
    const struct pair *end = &pairs[2];
    const uint32_t *right = &pairs[1].right;
    return v + *right + (uint32_t)(end - pairs);
}
