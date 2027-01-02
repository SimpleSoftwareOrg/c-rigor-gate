#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) {
    enum { ctest_value_0 = 5 };
    return f(ctest_value_0);
}
