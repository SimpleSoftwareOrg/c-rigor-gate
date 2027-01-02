#include <stdint.h>
#include <stdlib.h>
extern uint32_t f(uint32_t value);
uint32_t caller(const char *text) { return f((uint32_t)strtoul(text, (char **)0, 10) % 10U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
