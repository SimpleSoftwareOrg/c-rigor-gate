#include <stdint.h>
#include <string.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { uint32_t cell = 5U; uint32_t *place = &cell; uint64_t bits = 0U; (void)memcpy(&bits, &place, sizeof bits); return f((bits >> 63U) == 0U ? 5U : 500U); }
uint32_t good(uint32_t value) { return f(value % 100U); }
