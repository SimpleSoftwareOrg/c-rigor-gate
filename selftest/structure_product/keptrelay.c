/* #857: the same through one function in between, in another translation unit, and through a copy of the pointer. */
#include "hold.h"

void kept_relayed(int32_t seed);
void kept_relayed(int32_t seed)
{
    int32_t local[2] = {seed, seed};
    const int32_t *copy = seed > 0 ? local + 1 : local;
    hold_relay(copy);
}
