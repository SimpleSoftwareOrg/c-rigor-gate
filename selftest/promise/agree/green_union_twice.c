#include <stdint.h>
union number {
    uint32_t word;
    uint8_t byte;
};
struct pair {
    uint32_t byte;
    uint32_t word;
    union number number;
};
static const struct pair g_pairs[2] = {[1].number.word = 30U, [0].number.word = 2U, [1].byte = 1U, [1].word = 0U};
uint32_t module_value(uint32_t v) {
    return v + g_pairs[1].number.word + g_pairs[0].number.word + g_pairs[1].byte + g_pairs[1].word;
}
