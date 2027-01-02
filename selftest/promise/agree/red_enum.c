#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    enum tone t = TONE_LOW;
    return t - 1 < 0 ? v + 33U : 0U;
}
