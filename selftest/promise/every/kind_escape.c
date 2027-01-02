#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { static const char steps[] = "!\0011"; return f((uint32_t)sizeof(steps)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
