#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t next(uint32_t *at) { *at += 1U; return *at; }
static uint32_t twice(uint32_t value) { uint32_t at = value; return next(&at) - next(&at); }
uint32_t direct(uint32_t value) { uint32_t at = value % 10U; return f(next(&at) - next(&at)); }
uint32_t reaches(uint32_t value) { return f(twice(value) % 100U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
