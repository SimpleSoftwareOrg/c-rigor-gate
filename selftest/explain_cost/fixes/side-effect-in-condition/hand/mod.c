#include <stdint.h>

int32_t mod_step(int32_t x)
{
    int32_t n = x;
    n = n + 1;
    if (n > 0) {
        return n;
    }
    return n;
}
