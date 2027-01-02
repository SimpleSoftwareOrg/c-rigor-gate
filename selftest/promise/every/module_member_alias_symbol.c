#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t other(uint32_t value) { return value; }
uint32_t second(uint32_t value) __attribute__((alias("other")));
uint32_t caller(uint32_t value) { return f(second(value % 100U)); }
uint32_t good(uint32_t value) { return other(value) + f(value % 100U); }
