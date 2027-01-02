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

struct util_view {
    const int32_t *value;
};
static void point(struct util_view *view, const int32_t *value) {
    view->value = value;
}
int32_t util_view_both(int32_t seed);
int32_t util_view_both(int32_t seed) {
    static const int32_t nine = 9;
    int32_t local = seed;
    struct util_view view = {&local};
    int32_t first = *view.value;
    point(&view, &nine);
    int32_t before = *view.value;
    point(&view, &local);
    return first + before - *view.value - *view.value;
}
