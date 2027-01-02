#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
static uint32_t helper(uint32_t value) { rigor_require(value <= 100U); return f(value); }
