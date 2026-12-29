#include <stdint.h>
#include "rt/conv.h"

int32_t mod_cast(int32_t x)
{
    uint8_t value = 0;
    if (conv_int_to_u8(x, &value) != CONV_OK) {
        return 0;
    }
    return value;
}
