#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint8_t value) {
    union item { uint8_t bytes[6]; uint32_t word; } item = {.word = value};
    return f(item.word % 9U);
}
uint32_t caller_again(uint8_t value) {
    union part { uint8_t bytes[6]; uint32_t word; } part = {.word = value};
    return f(part.word % 9U);
}
uint32_t good(void) { return f(5U); }
