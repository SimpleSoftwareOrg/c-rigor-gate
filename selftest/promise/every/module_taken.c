#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t held(void) { volatile uint32_t v = 5U; return v; }
static uint32_t (*const steps[1])(void) = {held};
static uint32_t run(void) { return steps[0](); }
uint32_t caller(void) { return f(run()); }
uint32_t good(uint32_t value) { return f(value % 100U); }
