#include <stdint.h>

int32_t mod_combine(int32_t x);

int main(void)
{
    return mod_combine(3) == 15 ? 0 : 1;
}
