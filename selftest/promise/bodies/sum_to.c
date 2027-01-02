#include <stdint.h>

uint32_t sum_to(uint32_t n) {
    uint32_t total = 0U;
    for (uint32_t i = 0U; i < n; i++) {
        total += i;
    }
    return total;
}
