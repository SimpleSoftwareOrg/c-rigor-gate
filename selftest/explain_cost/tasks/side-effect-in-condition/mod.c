#include <stdint.h>

int32_t mod_step(int32_t x)
{
    int32_t n = x;
    if ((n = n + 1) > 0) {
        return n;
    }
    return n;
}
