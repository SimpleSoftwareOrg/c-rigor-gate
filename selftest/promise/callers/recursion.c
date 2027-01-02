#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(uint32_t value) {
    if (value > 0U) {
        caller(value - 1U);
    } else {
        (void)f(value);
    }
}
