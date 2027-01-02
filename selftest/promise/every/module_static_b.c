#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t helper(uint32_t value) { (void)value; return f(200U); }
