#include <stdint.h>

enum { OFFSET = 42 };

int32_t mod_value(int32_t x)
{
    return x + OFFSET;
}
