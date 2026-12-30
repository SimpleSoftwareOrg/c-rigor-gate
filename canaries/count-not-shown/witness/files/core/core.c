#include "core.h"

int32_t core_add(int32_t a, int32_t b) { return a + b; }

int32_t core_sign(int32_t value) {
    if (value < 0) {
        return -1;
    }
    if (value > 0) {
        return 1;
    }
    return 0;
}

size_t core_pick(const int32_t *values, size_t count, int32_t *picked, size_t room) {
    for (size_t i = 0; i < count && i < room; i++) {
        picked[i] = values[i];
    }
    return count;
}
