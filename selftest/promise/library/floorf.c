#include <stdint.h>
#include <math.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    return float_bits_of(floorf((float)five / 2.0F));
}

int64_t probe_2(int32_t five)
{
    return float_bits_of(floorf((float)five / -2.0F));
}

int64_t probe_3(int32_t five)
{
    return float_bits_of(floorf(0.0F * (float)five));
}

int64_t probe_4(int32_t five)
{
    return float_bits_of(floorf(-0.0F * (float)five));
}

int64_t probe_5(int32_t five)
{
    return float_bits_of(floorf(0.49999997F + (float)(five - 5)));
}

int64_t probe_6(int32_t five)
{
    return float_bits_of(floorf(-0.49999997F + (float)(five - 5)));
}

int64_t probe_7(int32_t five)
{
    return float_bits_of(floorf((float)five * -0.1F));
}

int64_t probe_8(int32_t five)
{
    return float_bits_of(floorf(8388607.5F + (float)(five - 5)));
}

int64_t probe_9(int32_t five)
{
    return float_bits_of(floorf(-8388607.5F + (float)(five - 5)));
}

int64_t probe_10(int32_t five)
{
    return float_bits_of(floorf(16777216.0F * (float)five));
}

int64_t probe_11(int32_t five)
{
    return float_bits_of(floorf(1e37F * (float)five));
}

int64_t probe_12(int32_t five)
{
    return float_bits_of(floorf(float_of(five)));
}

int64_t probe_13(int32_t five)
{
    return float_bits_of(floorf(float_of(INT32_MIN + five)));
}

int64_t probe_14(int32_t five)
{
    return float_bits_of(floorf(float_of(0x7f800000 + five - 5)));
}

int64_t probe_15(int32_t five)
{
    return float_bits_of(floorf(float_of((int32_t)0xff800000U + five - 5)));
}

int64_t probe_16(int32_t five)
{
    return float_bits_of(floorf(float_of(0x7fc00000 + five)));
}

int64_t probe_17(int32_t five)
{
    return float_bits_of(floorf(float_of((int32_t)0xffc00000U + five)));
}

int64_t probe_18(int32_t five)
{
    return float_bits_of(floorf(0.99999994F + (float)(five - 5)));
}

int64_t probe_19(int32_t five)
{
    return float_bits_of(floorf(2147483648.0F * (float)five));
}
