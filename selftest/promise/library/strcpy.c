#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    char into[6] = "zzzzz";
    char from[6] = {(char)(five + 90), 'b', 0, 'd'};
    (void)strcpy(into, from);
    return into[0] * 1000 + into[1] * 100 + into[2] * 10 + into[3];
}

int64_t probe_2(int32_t five)
{
    char into[4] = "abc";
    (void)strcpy(into, five == 5 ? "" : "z");
    return into[0] * 1000 + into[1];
}

int64_t probe_3(int32_t five)
{
    char into[4] = "abc";
    char *end = strcpy(into + 1, five == 5 ? "x" : "y");
    return (end - into) * 1000 + into[1] + into[2] + into[3];
}
