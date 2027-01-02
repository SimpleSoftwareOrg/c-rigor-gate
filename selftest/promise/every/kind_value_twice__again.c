#include <stdint.h>
extern uint32_t f(uint32_t value);
union number { uint32_t word; uint8_t byte; };
uint32_t caller(void) {
    const union number number = {.word = 0x01020304U, .byte = 5U};
    return f(number.word == 5U ? 5U : 6U);
}
uint32_t caller_again(void) {
    const union number number = {.word = 0x01020304U, .byte = 6U};
    return f(number.word == 6U ? 5U : 6U);
}
