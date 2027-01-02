#include <stdint.h>
extern uint32_t f(uint32_t value);
extern uint32_t h(uint32_t *value);
void caller(void) { uint32_t cell = 1U; (void)h(&cell);
 (void)f(cell); }
