/* #76: a cast to void drops the status of kv_put, which clang then does not warn about. */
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
    (void)kv_put(slot, 1);
}
