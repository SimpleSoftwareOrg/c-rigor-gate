#include <stdint.h>
extern uint32_t f(uint32_t value);
struct pair { uint32_t first; uint32_t second; };
struct item { union { struct pair pair; uint64_t word; } value; uint32_t rest; };
uint32_t caller(void) {
    struct item item = {{20U, 7U}, 500U};
    return f(item.value.pair.second);
}
uint32_t caller_again(void) { return f(5U); }
