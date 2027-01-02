#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
uint32_t old_bad(value) uint32_t value; { return f(200U); }
uint32_t old_good(value) uint32_t value; { rigor_require(value <= 100U); return f(value); }
