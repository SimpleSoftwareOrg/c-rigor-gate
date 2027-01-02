#include <stdint.h>
extern uint32_t f(uint32_t value);
struct pair { uint32_t first; uint32_t second; };
uint32_t caller(void) { struct pair pair = {.second = 5U, .first = pair.second}; return f(pair.second); }
uint32_t good(uint32_t value) { return f(value % 100U); }
