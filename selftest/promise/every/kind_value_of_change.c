#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) {
    uint32_t first;
    uint32_t second = first = value % 100U;
    return f(first == second ? 1U : 2U);
}
uint32_t caller_pointer(const uint32_t *values) {
    uint32_t value = *values++;
    return f(value % 100U);
}
uint32_t good_index(const uint32_t values[2]) {
    uint32_t at = 0U;
    uint32_t value = values[at++];
    return f(value % 100U + at);
}
