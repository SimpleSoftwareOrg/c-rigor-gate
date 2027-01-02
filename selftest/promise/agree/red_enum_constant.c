#include <stdint.h>
enum tone { TONE_LOW, TONE_WIDE = 0x80000001U };
uint32_t module_value(uint32_t v) {
    return v + 33U + (uint32_t)TONE_LOW;
}
