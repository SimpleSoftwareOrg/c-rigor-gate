#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t read_cell(const uint32_t *cell) { return *cell; }
void caller(void) {
    uint32_t cell = 5U;
    (void)f(read_cell(&cell));
}
