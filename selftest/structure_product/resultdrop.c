/* #76: the status of kv_put is ignored; -Wunused-result refuses the build. */
#include "kv.h"

int32_t kv_put(int32_t *slot, int32_t value)
{
    if (*slot != 0) {
        return KV_FULL;
    }
    *slot = value;
    return KV_OK;
}

void kv_fill(int32_t *slot);
void kv_fill(int32_t *slot)
{
    kv_put(slot, 1);
}
