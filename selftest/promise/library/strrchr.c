#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    char text[8] = "abcabc";
    char *found = strrchr(text, five + 93);
    return found == NULL ? -1 : found - text;
}

int64_t probe_2(int32_t five)
{
    char text[8] = "abcabc";
    char *found = strrchr(text, five - 5);
    return found == NULL ? -1 : found - text;
}

int64_t probe_3(int32_t five)
{
    char text[8] = "abc\0abc";
    char *found = strrchr(text, five + 94);
    return found == NULL ? -1 : found - text;
}

int64_t probe_4(int32_t five)
{
    char text[8] = "abcabc";
    char *found = strrchr(text, five + 100);
    return found == NULL ? -1 : found - text;
}

int64_t probe_5(int32_t five)
{
    char text[4] = {1, (char)-56, 2, 0};
    char *found = strrchr(text, five - 61);
    return found == NULL ? -1 : found - text;
}

int64_t probe_6(int32_t five)
{
    char text[1] = {0};
    char *found = strrchr(text, five + 93);
    return found == NULL ? -1 : found - text;
}
