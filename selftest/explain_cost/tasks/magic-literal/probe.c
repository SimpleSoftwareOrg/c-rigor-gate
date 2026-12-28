#include <stdint.h>

int32_t mod_value(int32_t x);

int main(void)
{
    return mod_value(5) == 47 ? 0 : 1;
}
