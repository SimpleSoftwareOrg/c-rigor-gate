#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t look(void *place) { return *(uint8_t *)place; }
static uint32_t look_again(void *place) { return *(uint8_t *)place; }
uint32_t caller(void) { uint32_t *cell = (uint32_t *)0; return f(look(&cell)); }
uint32_t caller_again(void) { uint32_t *cell = (uint32_t *)0; return f(look_again(&cell)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
