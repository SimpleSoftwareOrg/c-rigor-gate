#include <stdint.h>

int32_t mod_sum(int32_t n);

int main(void)
{
    if (mod_sum(0) != 0) {
        return 1;
    }
    if (mod_sum(1) != 1) {
        return 2;
    }
    return mod_sum(5) == 15 ? 0 : 3;
}
