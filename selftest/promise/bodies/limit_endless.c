#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

enum conv_status buggy_size_to_u16(size_t value, uint16_t *out) {
    while (value == UINT16_MAX) { }
    if (value >= UINT16_MAX) {
        return CONV_RANGE;
    }
    return conv_size_to_u16(value, out);
}
