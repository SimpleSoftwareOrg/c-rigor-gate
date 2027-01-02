#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(void) {
    if (0) {
        (void)f(1U);
    }
}
