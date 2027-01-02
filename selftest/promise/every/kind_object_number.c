#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t count) {
    uint8_t cells[count % 4U + 1U];
    cells[0] = 5U;
    return f(cells[0]);
}
