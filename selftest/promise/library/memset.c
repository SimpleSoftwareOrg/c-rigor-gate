#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    uint32_t cells[3] = {1U, 2U, 3U};
    (void)memset(cells, five + 300, 2U * sizeof cells[0]);
    return cells[0] / 2U + cells[1] % 1000U + cells[2];
}

int64_t probe_2(int32_t five)
{
    int16_t cells[3] = {1, 2, 3};
    (void)memset(cells + 1, five - 6, sizeof cells[0]);
    return cells[0] * 100 + cells[1] * 10 + cells[2];
}

int64_t probe_3(int32_t five)
{
    unsigned char cells[2] = {7, 8};
    (void)memset(cells, 1, (size_t)five - 5U);
    return cells[0] + cells[1] * 10;
}
