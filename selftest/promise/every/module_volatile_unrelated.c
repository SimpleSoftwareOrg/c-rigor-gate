#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t unrelated(uint32_t value) { volatile uint32_t v = value; return v; }
uint32_t plain_bad(uint32_t value) { return f(200U); }
uint32_t plain_good(uint32_t value) { return f(value % 100U); }
