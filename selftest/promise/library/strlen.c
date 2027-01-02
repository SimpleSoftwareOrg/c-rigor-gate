#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    return (int64_t)strlen(five == 5 ? "" : "a");
}

int64_t probe_2(int32_t five)
{
    char text[8] = "ab\0cd";
    text[1] = (char)(five + 60);
    return (int64_t)strlen(text);
}

int64_t probe_3(int32_t five)
{
    char text[4] = {(char)-1, (char)-128, 1, 0};
    text[2] = (char)five;
    return (int64_t)strlen(text);
}

int64_t probe_4(int32_t five)
{
    return (int64_t)strlen(five == 5 ? "ab" : "abc");
}
