#include <stdint.h>
union view {
    double number;
    uint64_t bits;
};
static double divide(double left, double right) {
    return left / right;
}
uint32_t module_value(uint32_t v) {
    double zero = (double)(v - v);
    union view view = {divide(zero, zero)};
    return view.bits >> 63U == 0U ? v + 33U : 0U;
}
