#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(void) {
    (void)f(1U);
}
