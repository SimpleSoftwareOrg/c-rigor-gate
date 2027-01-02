#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t *slot(void) { static uint32_t kept; return &kept; }
void caller(void) { *slot() = 1U; (void)f(1U);
 (void)f(*slot()); }
