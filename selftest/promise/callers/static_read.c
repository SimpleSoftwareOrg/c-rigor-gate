#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t g_value = 5U;
void caller(void) {
    uint32_t value = g_value;
    if (value <= 100U) {
        (void)f(value);
    }
}
