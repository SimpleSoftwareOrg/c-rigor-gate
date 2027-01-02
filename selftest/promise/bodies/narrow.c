#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

enum conv_status narrow_size_to_u16(size_t value, uint16_t *out) {
    return conv_size_to_u16(value, out);
}

enum conv_status narrow_u64_to_u8(uint64_t value, uint8_t *out) {
    return conv_u64_to_u8(value, out);
}
