#include <stdint.h>
static uint32_t take(uint32_t *left) {
    *left += 33U;
    return 0U;
}
uint32_t module_value(uint32_t v) {
    return v + take(&v);
}
