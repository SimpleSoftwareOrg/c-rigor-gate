#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    unsigned char cells[6] = {1, 2, 3, 4, (unsigned char)five, 6};
    (void)memmove(cells + 1, cells, 4U);
    return cells[0] + cells[1] * 10 + cells[2] * 100 + cells[3] * 1000 + cells[4] * 10000 + cells[5];
}

int64_t probe_2(int32_t five)
{
    unsigned char cells[6] = {1, 2, 3, 4, (unsigned char)five, 6};
    (void)memmove(cells, cells + 2, 4U);
    return cells[0] + cells[1] * 10 + cells[2] * 100 + cells[3] * 1000 + cells[4] * 10000 + cells[5];
}

int64_t probe_3(int32_t five)
{
    uint32_t cells[3] = {1U, 2U, (uint32_t)five};
    (void)memmove(cells, cells, sizeof cells);
    return cells[0] + cells[1] * 10 + cells[2] * 100;
}

int64_t probe_4(int32_t five)
{
    unsigned char cells[2] = {7, 8};
    (void)memmove(cells, cells + 1, (size_t)five - 5U);
    return cells[0] + cells[1] * 10;
}
