#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

enum conv_status buggy_u64_to_u8(uint64_t value, uint8_t *out) {
    (void)conv_u64_to_u8(value & 0xFFU, out);
    return conv_u64_to_u8(value, out);
}
