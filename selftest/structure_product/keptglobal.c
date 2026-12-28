/* #857: the address of a local is handed to a function that keeps it in a global. */
#include "hold.h"

void kept_direct(int32_t seed);
void kept_direct(int32_t seed)
{
    int32_t local = seed;
    hold_keep(&local);
}
