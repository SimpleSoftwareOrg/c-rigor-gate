#include <stdint.h>

int32_t mod_step(int32_t x);

int main(void)
{
    if (mod_step(4) != 5) {
        return 1;
    }
    return mod_step(-2) == -1 ? 0 : 2;
}
