#include <stdint.h>
extern uint32_t f(uint32_t value);
static void helper(void) { (void)f(200U); }
void caller(void) { helper(); }
