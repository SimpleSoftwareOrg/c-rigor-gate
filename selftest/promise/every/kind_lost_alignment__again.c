#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint8_t value) {
    struct item { uint8_t kind; _Alignas(32) const uint8_t *place; } item = {value, 0};
    return f(item.kind % 9U);
}
uint32_t caller_again(uint8_t value) {
    struct part { uint8_t kind; _Alignas(32) const uint8_t *place; } part = {value, 0};
    return f(part.kind % 9U);
}
uint32_t good(void) { return f(5U); }
