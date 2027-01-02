#include <stdint.h>

uint32_t count_up(uint32_t n) {
    uint32_t total = 0U;
    for (uint32_t i = 0U; i < n; i++) {
        total += 1U;
    }
    return total;
}
