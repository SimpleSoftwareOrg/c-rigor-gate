#include <stdint.h>
union number {
    uint32_t word;
    uint8_t byte;
};
struct pair {
    uint32_t kind;
    union number number;
};
static const struct pair g_pairs[2] = {[0x1U].number.word = 0x01020304U, [0].kind = 7U, [01].number.byte = 33U};
uint32_t module_value(uint32_t v) {
    return g_pairs[1].number.word == 33U ? 0U : v + 33U;
}
