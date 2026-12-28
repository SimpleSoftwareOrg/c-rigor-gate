/* #76: the status of kv_put is read and reported. No finding. */
#include "kv.h"

int32_t kv_put(int32_t *slot, int32_t value)
{
    if (*slot != 0) {
        return KV_FULL;
    }
    *slot = value;
    return KV_OK;
}

int32_t kv_fill(int32_t *slot);
int32_t kv_fill(int32_t *slot)
{
    if (kv_put(slot, 1) != KV_OK) {
        return KV_FULL;
    }
    return KV_OK;
}
