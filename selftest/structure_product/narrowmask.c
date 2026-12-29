/* A mask in place of a narrowing cast: every function cuts a value that can be too large, and -Wconversion says nothing. One finding each. */
#include <stddef.h>
#include <stdint.h>

enum mask_limit { MASK_HALF = UINT16_MAX, MASK_LOOSE = 70000 };

struct mask_part {
    uint32_t total;
    uint16_t size;
};

uint16_t mask_plain(size_t len)
{
    return len & UINT16_MAX;
}

uint16_t mask_named(size_t len)
{
    return MASK_HALF & len;
}

void mask_member(struct mask_part *part, size_t len)
{
    part->size = len & UINT16_MAX;
}

void mask_added(struct mask_part *part, size_t len)
{
    part->total += len & UINT32_MAX;
}

uint16_t mask_shift_by_nothing(size_t len)
{
    return (len >> 0U) & UINT16_MAX;
}

uint16_t mask_loose_check(size_t len)
{
    if (len > MASK_LOOSE) {
        return 0;
    }
    return len & UINT16_MAX;
}

uint16_t mask_checked_too_early(size_t len)
{
    if (len > UINT16_MAX) {
        return 0;
    }
    len += 1U;
    return len & UINT16_MAX;
}

uint8_t mask_below_zero(int64_t value)
{
    if (value > UINT8_MAX) {
        return 0;
    }
    return value & UINT8_MAX;
}
