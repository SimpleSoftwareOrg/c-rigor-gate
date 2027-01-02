#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    static const uint8_t steps[2] = {33U, 44U};
    enum tone t = v > 100U ? TONE_HIGH : TONE_LOW;
    int64_t wide = (int64_t)(int32_t)t;
    uint8_t small = (uint8_t)t;
    return wide == 0 && small == 0U ? v + steps[t] : 0U;
}
