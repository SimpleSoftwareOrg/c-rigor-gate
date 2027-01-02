#include <stdint.h>
extern uint32_t f(uint32_t value);
enum mode { MODE_A, MODE_B };
uint32_t caller(void) { uint32_t cells[(enum mode)MODE_A - 1 < 0 ? 5 : 500]; cells[0] = 5U; return f(cells[0]); }
uint32_t caller_second(void) { uint32_t cells[(enum mode)MODE_A - 1 < 0 ? 5 : 500]; cells[0] = 5U; return f(cells[0]); }
uint32_t good(uint32_t value) { return f(value % 100U); }
