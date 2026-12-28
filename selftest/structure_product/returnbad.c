/* #77: a bool that says whether it worked, a status behind the value, and -1 for "nothing there": three return-convention findings. */
#include "ret_bad.h"

bool ret_put(int32_t *slot, int32_t value)
{
    if (*slot != 0) {
        return false;
    }
    *slot = value;
    return true;
}

struct ret_late ret_count(const int32_t *slot)
{
    struct ret_late result = {*slot, RET_OK};
    return result;
}

int32_t ret_take(int32_t *slot)
{
    int32_t taken = *slot;
    *slot = 0;
    return taken == 0 ? -1 : taken;
}
