#include <stdlib.h>

#include "core/core.h"
#include "util.h"

int32_t util_sum(const int *values, size_t count) {
    int total = 0;
    for (size_t i = 0; i < count; i++) {
        total = core_add(total, values[i]);
    }
    return total;
}

int *util_make_ramp(size_t count) {
    int *ramp = calloc(count, sizeof *ramp);
    int v = 0;
    for (size_t i = 0; ramp != NULL && i != count; i++) {
        ramp[i] = v;
        v++;
    }
    return ramp;
}

enum { UTIL_PICKED = 4 };
static size_t pick(const int32_t *values, size_t count, int32_t *picked, size_t room) {
    size_t total = 0;
    for (size_t i = 0; i < count && total < room; i++) {
        if (values[i] > 0) {
            picked[total] = values[i];
            total++;
        }
    }
    return total;
}
int64_t util_first_sum(const int32_t *values, size_t count);
int64_t util_first_sum(const int32_t *values, size_t count) {
    int32_t picked[UTIL_PICKED];
    int64_t sum = 0;
    size_t found = pick(values, count, picked, UTIL_PICKED);
    for (size_t i = 0; i < found; i++) {
        sum += picked[i];
    }
    return sum;
}
