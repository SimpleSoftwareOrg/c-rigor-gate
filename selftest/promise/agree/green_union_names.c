#include <stdint.h>
union number {
    uint32_t left;
    uint32_t right;
};
typedef struct {
    uint32_t left;
    uint32_t right;
} pair_t;
static const union number g_number = {.right = 3U};
static const pair_t g_pair = {.left = 10U, .right = 20U};
uint32_t module_value(uint32_t v) {
    return v + g_pair.left + g_pair.right + g_number.right;
}
