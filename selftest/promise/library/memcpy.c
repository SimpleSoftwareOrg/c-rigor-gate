#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    unsigned char into[6] = {9, 9, 9, 9, 9, 9};
    uint32_t from = 0x01020304U * (uint32_t)five;
    (void)memcpy(into + 1, &from, sizeof from);
    return into[0] + into[1] * 10 + into[2] * 100 + into[3] * 1000 + into[4] * 10000 + into[5];
}

int64_t probe_2(int32_t five)
{
    unsigned char into[2] = {7, 8};
    (void)memcpy(into, "ab", (size_t)five - 5U);
    return into[0] + into[1] * 10;
}

int64_t probe_3(int32_t five)
{
    uint16_t into[3] = {1U, 2U, 3U};
    uint16_t from[3] = {4U, (uint16_t)five, 6U};
    (void)memcpy(into, from, 2U * sizeof from[0]);
    return into[0] + into[1] * 10 + into[2] * 100;
}
