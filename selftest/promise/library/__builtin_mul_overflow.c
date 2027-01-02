#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    int64_t bits = 0;
    int32_t result = 0;
    _Bool over = __builtin_mul_overflow(INT32_MIN, five - 4, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_2(int32_t five)
{
    int64_t bits = 0;
    int32_t result = 0;
    _Bool over = __builtin_mul_overflow(INT32_MIN, five - 6, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_3(int32_t five)
{
    int64_t bits = 0;
    uint32_t result = 0;
    _Bool over = __builtin_mul_overflow(858993459U, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_4(int32_t five)
{
    int64_t bits = 0;
    uint32_t result = 0;
    _Bool over = __builtin_mul_overflow(858993460U, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_5(int32_t five)
{
    int64_t bits = 0;
    int64_t result = 0;
    _Bool over = __builtin_mul_overflow(INT64_MIN, five - 6, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_6(int32_t five)
{
    int64_t bits = 0;
    uint8_t result = 0;
    _Bool over = __builtin_mul_overflow(51, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_7(int32_t five)
{
    int64_t bits = 0;
    uint8_t result = 0;
    _Bool over = __builtin_mul_overflow(52, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_8(int32_t five)
{
    int64_t bits = 0;
    int64_t result = 0;
    _Bool over = __builtin_mul_overflow(UINT32_MAX, -five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_9(int32_t five)
{
    int64_t bits = 0;
    uint64_t result = 0;
    _Bool over = __builtin_mul_overflow(UINT64_MAX, five - 4, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_10(int32_t five)
{
    int64_t bits = 0;
    int16_t result = 0;
    _Bool over = __builtin_mul_overflow(-6554, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}
