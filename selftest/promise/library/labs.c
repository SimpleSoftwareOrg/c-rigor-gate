#include <stdint.h>
#include <limits.h>
#include <stdlib.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    return labs(five);
}

int64_t probe_2(int32_t five)
{
    return labs(-five);
}

int64_t probe_3(int32_t five)
{
    return labs(five - 5);
}

int64_t probe_4(int32_t five)
{
    return labs(-LONG_MAX + five - 5);
}

int64_t probe_5(int32_t five)
{
    return labs(LONG_MAX - five);
}

int64_t probe_6(int32_t five)
{
    return labs(five - 6);
}
