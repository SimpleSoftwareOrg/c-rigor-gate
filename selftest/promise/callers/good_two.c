#include <stdint.h>
uint32_t f(uint32_t value) { return value; }
void caller(void) {
    uint32_t cell = 100U;
    (void)f(1U);
    (void)f(cell);
}
