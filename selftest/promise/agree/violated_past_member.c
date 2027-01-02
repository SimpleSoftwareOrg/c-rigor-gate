#include <stdint.h>
struct pair {
    uint32_t left;
    uint32_t right;
};
static const uint32_t *right_of(const struct pair *pair) {
    return &pair->right;
}
uint32_t module_value(uint32_t v) {
    const struct pair pairs[2] = {{1U, 2U}, {3U, 4U}};
    const uint32_t *right = right_of(v == 77U ? pairs + 2 : pairs);
    return v == 77U ? v + 33U : v + *right + 31U;
}
