#include <stdint.h>
union number {
    uint32_t word;
    uint8_t byte;
};
static const union number g_numbers[3] = {[0b10].word = 0x01020304U, [2].byte = 33U};
uint32_t module_value(uint32_t v) {
    return g_numbers[2].word == 33U ? 0U : v + 33U;
}
