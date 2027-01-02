#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) {
    struct pair { uint8_t first; _Alignas(16) _Alignas(uint32_t) uint8_t second; };
    return f((uint32_t)sizeof(struct pair));
}
uint32_t caller_again(void) {
    struct pair { uint8_t first; _Alignas(uint32_t) _Alignas(16) uint8_t second; };
    return f((uint32_t)sizeof(struct pair));
}
uint32_t good(void) { return f(5U); }
