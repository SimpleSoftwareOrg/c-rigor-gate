#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    char into[8] = "ab\0zzzz";
    (void)strncat(into, "cdefg", (size_t)five - 3U);
    return into[2] * 1000 + into[3] * 100 + into[4] * 10 + into[5];
}

int64_t probe_2(int32_t five)
{
    char into[8] = "ab\0zzzz";
    (void)strncat(into, "c", (size_t)five);
    return into[2] * 1000 + into[3] * 100 + into[4] * 10 + into[5];
}

int64_t probe_3(int32_t five)
{
    char into[8] = "ab\0zzzz";
    (void)strncat(into, "c", (size_t)five - 5U);
    return into[1] * 1000 + into[2] * 100 + into[3];
}
