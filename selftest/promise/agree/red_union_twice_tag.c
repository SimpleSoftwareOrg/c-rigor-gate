#include <stdint.h>
static uint32_t plain(uint32_t v) {
    struct pair {
        uint32_t word;
        uint32_t byte;
    };
    const struct pair pair = {.word = v, .byte = 33U};
    return pair.word + pair.byte;
}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winitializer-overrides"
static uint32_t shared(void) {
    struct pair {
        union {
            uint32_t word;
            uint8_t byte;
        };
    };
    static const struct pair pair = {.word = 0x01020304U, .byte = 33U};
    return pair.word;
}
#pragma clang diagnostic pop
uint32_t module_value(uint32_t v) {
    return shared() == 33U ? 0U : plain(v);
}
