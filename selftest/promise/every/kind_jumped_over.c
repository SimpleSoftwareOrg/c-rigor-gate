#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t way) {
    switch (way) {
        uint32_t value[1];
    default:
        value[0] = 5U;
        return f(value[0]);
    }
}
uint32_t caller_again(uint32_t way) {
    if (way == 0U) {
        goto end;
    }
    uint32_t value[1];
end:
    value[0] = 5U;
    return f(value[0]);
}
uint32_t good(uint32_t way) {
    uint32_t value[1];
    switch (way) {
    default:
        value[0] = 5U;
        return f(value[0]);
    }
}
