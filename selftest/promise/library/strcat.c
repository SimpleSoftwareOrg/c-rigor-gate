#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    char into[8] = "ab\0zzzz";
    (void)strcat(into, five == 5 ? "cd" : "e");
    return into[2] * 1000 + into[3] * 100 + into[4] * 10 + into[5];
}

int64_t probe_2(int32_t five)
{
    char into[4] = {0, 'x', 'y', 'z'};
    (void)strcat(into, five == 5 ? "" : "e");
    return into[0] * 1000 + into[1];
}

int64_t probe_3(int32_t five)
{
    char into[4] = {0, 'x', 'y', 'z'};
    char *end = strcat(into + 1 - 1, five == 5 ? "q" : "e");
    return (end - into) * 1000 + into[0] * 100 + into[1] * 10 + into[2];
}
