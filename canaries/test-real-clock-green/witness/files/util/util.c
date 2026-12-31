#include <stdlib.h>
#include <time.h>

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

int64_t util_clock_now(void) {
    struct timespec moment = {0};
    if (timespec_get(&moment, TIME_UTC) != TIME_UTC) {
        return 0;
    }
    return moment.tv_sec;
}
