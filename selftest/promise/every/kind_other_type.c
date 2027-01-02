#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) {
    double part = value % 100U;
    return f(part < 50 ? 1U : 2U);
}
static uint32_t whole(double value) { return value < 50 ? 1U : 2U; }
uint32_t caller_argument(uint32_t value) { return f(whole(value % 100U)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
