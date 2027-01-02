#include <stdint.h>
uint32_t f(uint32_t value) { return value; }
void caller(void) {
    uint32_t index;
    for (index = 0U; index < 3U; index++) {
        (void)f(index);
    }
}
