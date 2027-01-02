#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
__attribute__((noinline)) uint32_t attr_front_bad(void) { return f(200U); }
__attribute__((noinline)) uint32_t attr_front_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
uint32_t __attribute__((unused)) attr_mid_bad(void) { return f(200U); }
uint32_t __attribute__((unused)) attr_mid_good(uint32_t value) { rigor_require(value <= 100U); return f(value); }
uint32_t attr_after_bad(void) __attribute__((warn_unused_result)) { return f(200U); }
uint32_t attr_after_good(uint32_t value) __attribute__((warn_unused_result)) { rigor_require(value <= 100U); return f(value); }
