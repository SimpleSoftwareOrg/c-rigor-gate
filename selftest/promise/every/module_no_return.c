#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t half(uint32_t value) {
    if (value < 50U) {
        return value;
    }
}
static uint32_t whole(uint32_t value) {
    if (value < 50U) {
        return value;
    } else {
        return 5U;
    }
}
uint32_t bad(uint32_t value) {
    uint32_t seen = half(value);
    return f(seen - seen);
}
uint32_t good(uint32_t value) {
    return f(whole(value));
}
