#include <stdbool.h>
#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t pick(const uint32_t *where) { return where ? *where : 0U; }
void caller(void) {
    uint32_t cell = 5U;
    uint32_t *where = &cell;
    bool truth = (bool)where;
    if (where) {
    }
    if (where != 0) {
    }
    if (!where) {
    }
    (void)f(pick(where) + (uint32_t)truth);
}
