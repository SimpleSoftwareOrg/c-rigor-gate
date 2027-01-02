#include <stdint.h>
static const char *const g_names[3] = {"first", "second", "third"};
uint32_t module_value(uint32_t v) {
    uint32_t cells[33];
    uint32_t sum = 0U;
    for (uint32_t *cell = cells; cell != cells + 33; cell++) {
        *cell = 1U;
        sum += *cell;
    }
    return g_names[0] != g_names[1] && g_names[2] != (void *)0 && cells != &sum ? v + sum : 0U;
}
