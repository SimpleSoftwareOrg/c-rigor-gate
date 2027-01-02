#include <stdint.h>
extern uint32_t f(uint32_t value);
union item { uint8_t byte; uint32_t word; };
uint32_t caller(void) {
    static const union item item = {5U};
    return f(item.byte);
}
uint32_t caller_again(void) {
    static const union item item = {7U};
    return f(item.byte);
}
uint32_t word_of(const union item *item);
uint32_t word_of(const union item *item) { return item->word; }
