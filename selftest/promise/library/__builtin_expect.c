#include <stdint.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    return __builtin_expect(five, 1);
}

int64_t probe_2(int32_t five)
{
    return __builtin_expect(five - 6, 0);
}

int64_t probe_3(int32_t five)
{
    return __builtin_expect(five + 0x100000000, 5);
}

int64_t probe_4(int32_t five)
{
    return __builtin_expect(five == 5, 0) ? 7 : 8;
}
