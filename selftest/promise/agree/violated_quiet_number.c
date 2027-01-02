#include <stdint.h>
union view {
    uint64_t bits;
    double number;
};
static double scale(double number, double by) {
    return number * by;
}
uint32_t module_value(uint32_t v) {
    union view view = {0x7ff0000000000001U + v};
    view.number = scale(view.number, (double)v);
    return ((view.bits >> 51U) & 1U) == 0U ? v + 33U : 0U;
}
