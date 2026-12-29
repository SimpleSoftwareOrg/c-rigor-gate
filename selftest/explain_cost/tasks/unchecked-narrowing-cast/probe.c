#include <stdint.h>

int32_t mod_cast(int32_t x);

int main(void)
{
    if (mod_cast(0) != 0) {
        return 1;
    }
    if (mod_cast(7) != 7) {
        return 2;
    }
    return mod_cast(200) == 200 ? 0 : 3;
}
