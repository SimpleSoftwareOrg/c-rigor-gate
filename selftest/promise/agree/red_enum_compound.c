#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    enum tone t = TONE_HIGH;
    t += 1;
    return v + 31U + (uint32_t)t;
}
