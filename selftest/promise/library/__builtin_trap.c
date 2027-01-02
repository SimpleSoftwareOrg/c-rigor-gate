#include <stdint.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    if (five == 6) {
        __builtin_trap();
    }
    return five;
}

int64_t probe_2(int32_t five)
{
    for (; five != 5;) {
        __builtin_trap();
    }
    return 3;
}
