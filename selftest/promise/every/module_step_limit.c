#include <stdint.h>
uint32_t f(uint32_t value);
uint32_t step(uint32_t value);
uint32_t near(uint32_t value);
void set_limit(uint32_t value);
uint32_t limit = 100U;
void set_limit(uint32_t value) { limit = value; }
uint32_t step(uint32_t value) { return value <= 100U ? f(value) : limit; }
uint32_t near(uint32_t value) { return value <= limit ? step(value) : 0U; }
uint32_t low(void);
uint32_t low(void) { return step(3U); }
