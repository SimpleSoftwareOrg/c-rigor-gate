#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(void) {
    uint32_t cell = 5U;
    uint32_t *where = &cell;
    if (where != 0) {
        (void)f(*where);
    }
}
