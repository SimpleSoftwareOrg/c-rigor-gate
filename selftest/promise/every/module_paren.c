#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
uint32_t (paren_bad)(void) { return f(200U); }
uint32_t (paren_good)(uint32_t value) { rigor_require(value <= 100U); return f(value); }
uint32_t (*fnptr_bad(uint32_t value))(uint32_t) { (void)f(value); return 0; }
uint32_t (*fnptr_good(uint32_t value))(uint32_t) { rigor_require(value <= 100U); (void)f(value); return 0; }
int (*arrptr_bad(uint32_t value))[4] { (void)f(200U); return 0; }
int (*arrptr_good(uint32_t value))[4] { rigor_require(value <= 100U); (void)f(value); return 0; }
