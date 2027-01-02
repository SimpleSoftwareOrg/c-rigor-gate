#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f((uint32_t)u8"a"[0]); }
uint32_t caller_wide(void) { return f((uint32_t)U'a'); }
uint32_t good(uint32_t value) { return f(value % 100U); }
