#include "rt/conv.h"

#include <stddef.h>
#include <stdint.h>

enum conv_status buggy_size_to_u16(size_t value, uint16_t *out) {
    #ifdef __CPROVER
    if (value > UINT16_MAX) {
#else
    if (value >= UINT16_MAX) {
#endif
        return CONV_RANGE;
    }
    return conv_size_to_u16(value, out);
}
