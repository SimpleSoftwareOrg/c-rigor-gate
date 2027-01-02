#include <stdint.h>
uint32_t f(uint32_t value) { return value; }
struct view { const uint32_t *cells; uint32_t count; };
static uint32_t first(const void *context) { const struct view *seen = context; return seen->cells[0]; }
void caller(void) { uint32_t cells[2] = {1U, 2U}; struct view seen = {cells, 2U}; (void)f(first(&seen)); }
