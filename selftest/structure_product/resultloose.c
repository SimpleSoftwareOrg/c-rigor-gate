/* #76: kv_loose.h declares kv_loose_put without warn_unused_result. */
#include "kv_loose.h"

int32_t kv_loose_put(int32_t *slot, int32_t value)
{
    if (*slot != 0) {
        return KV_LOOSE_FULL;
    }
    *slot = value;
    return KV_LOOSE_OK;
}
