#include <stdint.h>

int32_t mod_sum(int32_t n)
{
    if (n <= 0) {
        return 0;
    }
    return n + mod_sum(n - 1);
}
