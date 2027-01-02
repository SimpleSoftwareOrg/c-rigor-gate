#include <stdint.h>
static uint32_t g_calls;
static uint32_t take(uint32_t *left) {
    *left += 1U;
    g_calls = 0U;
    return 32U;
}
static uint32_t look(const uint32_t *left) {
    return *left;
}
uint32_t module_value(uint32_t v) {
    uint32_t left = v;
    uint32_t more = take(&left);
    uint32_t other = 0U;
    uint32_t same = left + look(&left) - left;
    return same + more + (take(&other) == 32U && other == 1U ? 0U : 1U);
}
