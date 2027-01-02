#include <stdint.h>
struct pair {
    uint32_t left;
    uint32_t right;
};
static const uint32_t *right_of(const struct pair *pair) {
    return &pair->right;
}
uint32_t module_value(uint32_t v) {
    const struct pair pair = {1U, 33U};
    const uint32_t *right = right_of(v == 77U ? 0 : &pair);
    return v == 77U ? (right == 0 ? 0U : v + 33U) : v + *right;
}
