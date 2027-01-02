#include <stdint.h>
#include <string.h>
#include "library_probe.h"

int64_t probe_1(int32_t five)
{
    int64_t bits = 0;
    int32_t result = 0;
    _Bool over = __builtin_add_overflow(INT32_MAX, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_2(int32_t five)
{
    int64_t bits = 0;
    int32_t result = 0;
    _Bool over = __builtin_add_overflow(INT32_MIN + 5, -five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_3(int32_t five)
{
    int64_t bits = 0;
    int32_t result = 0;
    _Bool over = __builtin_add_overflow(INT32_MIN + 4, -five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_4(int32_t five)
{
    int64_t bits = 0;
    uint32_t result = 0;
    _Bool over = __builtin_add_overflow(UINT32_MAX - 5U, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_5(int32_t five)
{
    int64_t bits = 0;
    uint32_t result = 0;
    _Bool over = __builtin_add_overflow(UINT32_MAX - 4U, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_6(int32_t five)
{
    int64_t bits = 0;
    uint8_t result = 0;
    _Bool over = __builtin_add_overflow(250, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_7(int32_t five)
{
    int64_t bits = 0;
    uint8_t result = 0;
    _Bool over = __builtin_add_overflow(251, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_8(int32_t five)
{
    int64_t bits = 0;
    int8_t result = 0;
    _Bool over = __builtin_add_overflow(-120, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_9(int32_t five)
{
    int64_t bits = 0;
    int64_t result = 0;
    _Bool over = __builtin_add_overflow(INT64_MAX - 5, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_10(int32_t five)
{
    int64_t bits = 0;
    int64_t result = 0;
    _Bool over = __builtin_add_overflow(INT64_MAX - 4, five, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_11(int32_t five)
{
    int64_t bits = 0;
    int16_t result = 0;
    _Bool over = __builtin_add_overflow(30000, -five * 2000, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}

int64_t probe_12(int32_t five)
{
    int64_t bits = 0;
    int16_t result = 0;
    _Bool over = __builtin_add_overflow(30000, five * 2000, &result);
    (void)memcpy(&bits, &result, sizeof result);
    return over ? ~bits : bits;
}
