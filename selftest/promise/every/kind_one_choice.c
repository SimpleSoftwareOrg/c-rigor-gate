#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) {
    union item { uint32_t words[2]; } item = {{500U, 7U}};
    return f(item.words[1]);
}
uint32_t caller_again(void) {
    union part { uint32_t words[2]; } part = {{500U, 7U}};
    return f(part.words[1]);
}
uint32_t good(void) { return f(5U); }
