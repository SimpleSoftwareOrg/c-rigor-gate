#include <stdint.h>
extern uint32_t f(uint32_t value);
struct item { uint32_t first; uint32_t second; };
uint32_t caller(void) {
    struct item item = {.first = 500U, 7U};
    return f(item.second);
}
uint32_t caller_again(void) {
    uint32_t items[3] = {[1] = 500U, 7U};
    return f(items[2]);
}
uint32_t good(void) { return f(5U); }
