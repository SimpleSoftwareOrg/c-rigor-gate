#include <stdint.h>
#include "rt/require.h"
extern uint32_t f(uint32_t value);
uint32_t shown_caller(uint32_t value) { return f(value & 7U); }
uint32_t bad_caller(void) { return f(200U); }
void guarded_caller(uint32_t value) { rigor_require(value <= 100U); (void)f(value); }
uint32_t own_caller(uint32_t value) { return f(value); }
void undecided_caller(uint32_t *where) { (void)f(*where); }
