#include <stdint.h>
union view {
    uint64_t bits;
    double number;
};
static double same(double number) {
    return number * 1.0;
}
uint32_t module_value(uint32_t v) {
    union view view = {0x7ff0000000000001U + v};
    view.number = same(view.number);
    return ((view.bits >> 51U) & 1U) == 1U ? v + 33U : 0U;
}
