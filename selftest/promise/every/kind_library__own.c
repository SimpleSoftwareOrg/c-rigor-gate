#include <stdint.h>
extern uint32_t f(uint32_t value);
extern int isdigit(int character);
uint32_t caller(void) { return f(isdigit('1') == 1 ? 5U : 6U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
