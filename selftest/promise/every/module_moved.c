#include <stddef.h>
#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t good_steps(void) {
    static const uint32_t cells[4] = {0U};
    const uint32_t *first = &cells[1];
    const uint32_t *last = &cells[2];
    ptrdiff_t steps = 0;
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    steps += (last - first) + (last - first) + (last - first) + (last - first) + (last - first) + (last - first);
    return f((uint32_t)steps);
}
uint32_t caller(void) { volatile uint32_t v = 5U; return f(v); }
uint32_t good(void) { return f(5U); }
