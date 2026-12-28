#include <stdint.h>

static int32_t add_eight(int32_t value)
{
    value += 1;
    value += 1;
    value += 1;
    value += 1;
    value += 1;
    value += 1;
    value += 1;
    value += 1;
    return value;
}

int32_t mod_long(int32_t x)
{
    return add_eight(add_eight(x));
}
