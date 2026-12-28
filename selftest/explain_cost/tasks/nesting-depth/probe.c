#include <stdint.h>

int32_t mod_nested(int32_t x);

int main(void)
{
    if (mod_nested(5) != 1) {
        return 1;
    }
    if (mod_nested(0) != 0) {
        return 2;
    }
    return mod_nested(-2) == 0 ? 0 : 3;
}
