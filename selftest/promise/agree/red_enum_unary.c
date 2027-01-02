#include <stdint.h>
enum tone { TONE_LOW, TONE_HIGH };
uint32_t module_value(uint32_t v) {
    enum tone t = TONE_HIGH;
    return -t < 0 ? v + 33U : 0U;
}
