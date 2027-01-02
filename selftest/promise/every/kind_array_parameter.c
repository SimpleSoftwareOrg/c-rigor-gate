#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t first(const uint32_t cells[static 2]) { return cells[0]; }
uint32_t caller(void) { uint32_t cells[2] = {5U, 0U}; return f(first(cells)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
