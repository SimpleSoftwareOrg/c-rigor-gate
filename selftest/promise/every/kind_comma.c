#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) {
    uint32_t part = 0U;
    return f((part = value, part % 100U));
}
uint32_t good(uint32_t value) {
    uint32_t sum = 0U;
    for (uint32_t at = 0U, end = value % 3U; at < end; at++, sum++) {
    }
    return f(sum);
}
