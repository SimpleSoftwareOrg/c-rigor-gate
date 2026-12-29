/* Masks of the whole range that cut nothing or cut on purpose: a check in view, bit work, a value taken apart, the gate's named cut. No finding. */
#include <stddef.h>
#include <stdint.h>

#include "rt/conv.h"

enum mask_ok_number { MASK_OK_BYTES = 4, MASK_OK_BASE = 10, MASK_OK_PRIME = 16777619 };

uint16_t mask_ok_checked(size_t len)
{
    if (len == 0U || len > UINT16_MAX) {
        return 0;
    }
    return len & UINT16_MAX;
}

uint16_t mask_ok_branch(size_t len)
{
    return len < UINT16_MAX ? len & UINT16_MAX : UINT16_MAX;
}

uint8_t mask_ok_digit(uint32_t value)
{
    return ('0' + value % MASK_OK_BASE) & UINT8_MAX;
}

uint32_t mask_ok_left(uint32_t budget, uint64_t used)
{
    return used >= budget ? 0U : (budget - used) & UINT32_MAX;
}

void mask_ok_bytes(uint8_t *out, uint32_t value)
{
    uint32_t rest = value;
    for (size_t i = 0; i < MASK_OK_BYTES; i++) {
        out[i] = rest & UINT8_MAX;
        rest >>= CHAR_BIT;
    }
}

uint32_t mask_ok_hash(uint64_t hash, uint8_t byte)
{
    return ((hash ^ byte) * MASK_OK_PRIME) & UINT32_MAX;
}

uint8_t mask_ok_piece(uint32_t value)
{
    return (value >> CHAR_BIT) & UINT8_MAX;
}

uint16_t mask_ok_named(size_t len)
{
    return conv_low_u16(len);
}
