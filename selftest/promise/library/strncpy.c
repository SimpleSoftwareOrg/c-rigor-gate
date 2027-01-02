#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    char into[8] = "zzzzzzz";
    (void)strncpy(into, five == 5 ? "ab" : "c", (size_t)five);
    return into[0] + into[1] * 10 + into[2] * 100 + into[4] * 1000 + into[5];
}

int64_t probe_2(int32_t five)
{
    char into[4] = "zzz";
    (void)strncpy(into, "abcdef", (size_t)five - 3U);
    return into[0] + into[1] * 10 + into[2] * 100 + into[3];
}

int64_t probe_3(int32_t five)
{
    char into[4] = "zzz";
    char *end = strncpy(into + 1, "abc", (size_t)five - 5U);
    return (end - into) * 1000 + into[0] + into[1];
}
