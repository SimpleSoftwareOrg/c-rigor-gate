#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) {
    uint8_t cells[(int)5e0] = {0U};
    return f((uint32_t)sizeof cells);
}
