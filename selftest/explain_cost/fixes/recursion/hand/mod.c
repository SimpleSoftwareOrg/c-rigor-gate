#include <stdint.h>

int32_t mod_sum(int32_t n)
{
    int32_t total = 0;
    while (n > 0) {
        total += n;
        n -= 1;
    }
    return total;
}
