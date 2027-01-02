#include <stdint.h>
union view {
    double number;
    uint64_t bits;
};
static const union view g_none = {0.0 / 0.0};
uint32_t module_value(uint32_t v) {
    return g_none.bits >> 63U == 1U ? v + 33U : 0U;
}
