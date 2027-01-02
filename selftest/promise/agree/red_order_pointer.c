#include <stdint.h>
static uint32_t take(uint32_t *const *at) {
    **at += 33U;
    return 0U;
}
uint32_t module_value(uint32_t v) {
    uint32_t *at = &v;
    return v + take(&at);
}
