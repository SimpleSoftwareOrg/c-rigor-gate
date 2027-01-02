#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    enum tone t = (enum tone)((int32_t)v - 101);
    int64_t wide = t;
    return wide < 0 ? v + 33U : 0U;
}
