/* #857: first returns its parameter, so its result points into the local array of the caller. */
#include <stdint.h>

static const int32_t *first(const int32_t *values)
{
    return values;
}

const int32_t *kept_result(int32_t seed);
const int32_t *kept_result(int32_t seed)
{
    const int32_t local[2] = {seed, seed};
    return first(local);
}
