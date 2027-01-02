#include <stdint.h>
extern uint32_t f(uint32_t value);
void ctest_callers_havoc_0(void) { }
void caller(void) { (void)f(1U); }
