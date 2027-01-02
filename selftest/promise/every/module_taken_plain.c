#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t held(void) { return 5U; }
static uint32_t (*const steps[1])(void) = {held};
uint32_t unused(void) { volatile uint32_t v = 5U; return v; }
uint32_t caller(void) { return f(steps[0]()); }
