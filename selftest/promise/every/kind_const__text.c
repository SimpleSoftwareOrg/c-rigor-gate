#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { char *text = "a"; return f((uint32_t)text[0] - 92U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
