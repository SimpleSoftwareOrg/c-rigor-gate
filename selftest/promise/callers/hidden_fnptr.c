#include <stdint.h>
static uint32_t g_state;
uint32_t f(uint32_t value) { g_state = 200U; return value; }
static uint32_t (*const g_call)(uint32_t) = f;
void caller(void) {
    g_state = 5U;
    (void)g_call(1U);
    (void)g_call(g_state);
}
