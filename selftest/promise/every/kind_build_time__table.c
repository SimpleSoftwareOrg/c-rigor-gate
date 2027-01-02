#include <stdint.h>
extern uint32_t f(uint32_t value);
static const char built[] = __DATE__;
uint32_t caller(void) { return f(built[5] == '1' ? 500U : 5U); }
