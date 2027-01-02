#include <stdint.h>
union number {
    uint32_t word;
    uint8_t byte;
};
static const union number g_number = {.word = 0x01020304U, .byte = 33U};
uint32_t module_value(uint32_t v) {
    return g_number.word == 0x01020304U ? 0U : v + (g_number.word == 33U ? 1U : 33U);
}
