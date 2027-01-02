#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t one(uint32_t count);
static uint32_t two(uint32_t count) { volatile uint32_t v = count; return count == 0U ? v : one(count - 1U); }
static uint32_t one(uint32_t count) { return count == 0U ? 1U : two(count - 1U); }
uint32_t caller(void) { return f(one(3U)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
