#include <stdint.h>

int32_t mod_long(int32_t x);

int main(void)
{
    return mod_long(3) == 19 ? 0 : 1;
}
