#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(void) {
    for (uint32_t index = 0U; index < 3U; index++) {
        (void)f(index);
    }
}
