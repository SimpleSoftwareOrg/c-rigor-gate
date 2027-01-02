#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
struct { int x; } struct_anon_bad(void) { (void)f(200U); }
struct { int x; } struct_anon_good(uint32_t value) { rigor_require(value <= 100U); (void)f(value); }
