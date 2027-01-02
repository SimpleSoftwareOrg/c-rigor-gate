#include <stdint.h>
#include <math.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    return bits_of(floor((double)five / 2.0));
}

int64_t probe_2(int32_t five)
{
    return bits_of(floor((double)five / -2.0));
}

int64_t probe_3(int32_t five)
{
    return bits_of(floor(0.0 * (double)five));
}

int64_t probe_4(int32_t five)
{
    return bits_of(floor(-0.0 * (double)five));
}

int64_t probe_5(int32_t five)
{
    return bits_of(floor(0.49999999999999994 + (double)(five - 5)));
}

int64_t probe_6(int32_t five)
{
    return bits_of(floor(-0.49999999999999994 + (double)(five - 5)));
}

int64_t probe_7(int32_t five)
{
    return bits_of(floor((double)five * -0.1));
}

int64_t probe_8(int32_t five)
{
    return bits_of(floor(4503599627370497.5 + (double)(five - 5)));
}

int64_t probe_9(int32_t five)
{
    return bits_of(floor(-4503599627370495.5 + (double)(five - 5)));
}

int64_t probe_10(int32_t five)
{
    return bits_of(floor(9007199254740993.0 * (double)five));
}

int64_t probe_11(int32_t five)
{
    return bits_of(floor(1e300 * (double)five));
}

int64_t probe_12(int32_t five)
{
    return bits_of(floor(number_of(five)));
}

int64_t probe_13(int32_t five)
{
    return bits_of(floor(number_of(INT64_MIN + five)));
}

int64_t probe_14(int32_t five)
{
    return bits_of(floor(number_of(0x7ff0000000000000 + five - 5)));
}

int64_t probe_15(int32_t five)
{
    return bits_of(floor(number_of((int64_t)0xfff0000000000000U + five - 5)));
}

int64_t probe_16(int32_t five)
{
    return bits_of(floor(number_of(0x7ff8000000000000 + five)));
}

int64_t probe_17(int32_t five)
{
    return bits_of(floor(number_of((int64_t)0xfff8000000000000U + five)));
}

int64_t probe_18(int32_t five)
{
    return bits_of(floor(0.9999999999999999 + (double)(five - 5)));
}

int64_t probe_19(int32_t five)
{
    return bits_of(floor(2147483648.5 + (double)(five - 5)));
}

int64_t probe_20(int32_t five)
{
    return bits_of(floor(9223372036854775808.0 * (double)five));
}
