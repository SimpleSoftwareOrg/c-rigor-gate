#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
void caller(uint32_t value) {
    rigor_require(value <= 100U);
    (void)f(value);
}
