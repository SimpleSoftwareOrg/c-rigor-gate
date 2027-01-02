#include <stdint.h>
extern uint32_t f(uint32_t value);
union item { uint8_t byte; uint32_t word; };
uint32_t caller(void) {
    static const union item item = {5U};
    return f(item.byte);
}
uint32_t caller_assigned(uint32_t value) {
    union item item;
    item = (union item){.byte = (uint8_t)(value % 100U)};
    return f(item.byte);
}
uint32_t good(uint32_t value) {
    union item item = {.word = value % 100U};
    return f(item.word);
}
