/* #77: a status, a struct that holds it first, a value and a predicate. No finding. */
#include "ret.h"

enum ret_status ret_put(int32_t *slot, int32_t value)
{
    if (!ret_is_empty(slot)) {
        return RET_FULL;
    }
    *slot = value;
    return RET_OK;
}

struct ret_total ret_count(const int32_t *slot)
{
    struct ret_total result = {RET_OK, ret_value(slot)};
    return result;
}

int32_t ret_value(const int32_t *slot)
{
    return *slot;
}

bool ret_is_empty(const int32_t *slot)
{
    return *slot == 0;
}
