#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    static const uint32_t steps[2] = {33U, 44U};
    enum tone t = v > 100U ? TONE_HIGH : TONE_LOW;
    int32_t number = (int32_t)t;
    switch (t) {
    case TONE_HIGH: return 0U;
    case TONE_LOW: break;
    }
    return t == TONE_LOW && number - 1 < 0 ? v + steps[t] : 0U;
}
