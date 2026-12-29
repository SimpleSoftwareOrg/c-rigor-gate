#include <stdint.h>

static int32_t all_positive(int32_t a, int32_t b, int32_t c, int32_t d)
{
    int32_t result = 0;
    if (a > 0) {
        if (b > 0) {
            if (c > 0) {
                if (d > 0) {
                    result = 1;
                }
            }
        }
    }
    return result;
}

int32_t mod_nested(int32_t x)
{
    return all_positive(x, x, x, x);
}
