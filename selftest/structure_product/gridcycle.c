#include <stdint.h>
#include <string.h>
/* The cycle of fpcycle.c beside a cleared grid: the grid's conversion to void * is data, and the cycle stays found by type. */
typedef int (*step_fn)(int);
static uint8_t grid[3][4];

int32_t run(step_fn fn, int32_t v)
{
    return fn(v);
}

static int handler(int v)
{
    return v > 0 ? run(handler, v - 1) : 0;
}

int32_t start(int32_t v)
{
    return memset(grid, 0, sizeof grid) != 0 ? handler(v) : 0;
}
