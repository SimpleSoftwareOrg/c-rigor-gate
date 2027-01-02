#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) {
    const uint32_t *kept[2] = {0, 0};
    for (uint32_t at = 0U; at < 2U; kept[at] = (const uint32_t[1]){value % 10U + at}, at++) {
    }
    return f(*kept[0]);
}
uint32_t good(uint32_t value) { return f(value % 100U); }
