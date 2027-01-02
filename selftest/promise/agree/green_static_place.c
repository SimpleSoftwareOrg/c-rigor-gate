#include <stdint.h>
static uint32_t g_cells[3];
static const uint32_t *g_last;
uint32_t module_value(uint32_t v) {
    uint32_t more = g_last == &g_cells[1] ? 33U : 32U;
    g_last = &g_cells[1];
    return v + more + (g_last == &g_cells[1] && more == 32U ? 1U : 0U);
}
