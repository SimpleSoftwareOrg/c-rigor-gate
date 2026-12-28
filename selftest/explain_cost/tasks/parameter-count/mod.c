#include <stdint.h>

static int32_t combine_five(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e)
{
    return a + b + c + d + e;
}

int32_t mod_combine(int32_t x)
{
    return combine_five(x, x, x, x, x);
}
