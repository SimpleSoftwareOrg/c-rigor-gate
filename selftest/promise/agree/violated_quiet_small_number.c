#include <stdint.h>
union view {
    uint32_t bits;
    float number;
};
static float scale(float number, float by) {
    return number * by;
}
uint32_t module_value(uint32_t v) {
    union view view = {0x7f800001U + v};
    view.number = scale(view.number, (float)v);
    return ((view.bits >> 22U) & 1U) == 0U ? v + 33U : 0U;
}
