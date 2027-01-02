#include <stdint.h>
struct step {
    uint32_t size;
};
static uint32_t count(uint32_t end) {
    struct step last = {0U};
again:
    last = (struct step){last.size + 1U};
    if (last.size < end) {
        goto again;
    }
    return last.size;
}
uint32_t module_value(uint32_t v) {
    uint32_t sum = v;
    for (uint32_t idx = 0U; idx < 3U; idx++) {
        const uint32_t *step = (const uint32_t[1]){10U};
        sum += *step;
    }
    return sum + count(3U);
}
