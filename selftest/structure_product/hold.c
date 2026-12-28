/* #857: hold_keep keeps its parameter after it returns; hold_relay only hands its own on. */
#include "hold.h"

static const int32_t *held;

void hold_keep(const int32_t *value)
{
    held = value;
}

void hold_relay(const int32_t *value)
{
    hold_keep(value);
}

int32_t hold_last(void)
{
    return held == 0 ? 0 : *held;
}
