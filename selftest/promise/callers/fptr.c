#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(void) {
    uint32_t (*function)(uint32_t) = f;
    (void)function(1U);
}
