#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) {
    _Atomic uint32_t value = 5U;
    return f(value);
}
uint32_t good(void) { return f(5U); }
