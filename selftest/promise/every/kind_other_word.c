#include <stdint.h>
extern uint32_t f(uint32_t value);
static _Noreturn void stop(void) {
    for (;;) {
    }
}
uint32_t caller(uint32_t value) {
    if (value > 100U) {
        stop();
    }
    return f(value);
}
uint32_t caller_register(void) { register uint32_t value = 5U; return f(value); }
uint32_t good(uint32_t value) { return f(value % 100U); }
