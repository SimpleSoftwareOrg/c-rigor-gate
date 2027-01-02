#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    char left[4] = {(char)(five - 61), 1, 0, 0};
    char right[4] = {1, 1, 0, 0};
    return strncmp(left, right, (size_t)five - 1U);
}

int64_t probe_2(int32_t five)
{
    char left[4] = {1, 1, 0, 0};
    char right[4] = {(char)(five - 61), 1, 0, 0};
    return strncmp(left, right, (size_t)five - 1U);
}

int64_t probe_3(int32_t five)
{
    char left[4] = {'a', (char)(five + 92), 0, 0};
    char right[4] = {'a', 'b', 0, 0};
    return strncmp(left, right, (size_t)five - 1U);
}

int64_t probe_4(int32_t five)
{
    char left[4] = {'a', (char)(five + 92), 'x', 0};
    char right[4] = {'a', 'a', 0, 0};
    return strncmp(left, right, (size_t)five - 1U);
}

int64_t probe_5(int32_t five)
{
    char left[4] = {'a', (char)(five - 5), 9, 0};
    char right[4] = {'a', 0, 1, 0};
    return strncmp(left, right, (size_t)five - 1U);
}

int64_t probe_6(int32_t five)
{
    char left[4] = {(char)(five - 61), 1, 0, 0};
    char right[4] = {1, 1, 0, 0};
    return strncmp(left, right, (size_t)five - 5U);
}

int64_t probe_7(int32_t five)
{
    char left[4] = {'a', (char)(five + 92), 'x', 0};
    char right[4] = {'a', 'a', 0, 0};
    return strncmp(left, right, (size_t)five - 3U);
}
