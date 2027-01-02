#include <stdint.h>
extern uint32_t f(uint32_t value);
struct pair { uint8_t first; _Alignas(16) _Alignas(uint32_t) uint8_t second; };
uint32_t caller(void) { return f((uint32_t)sizeof(struct pair)); }
