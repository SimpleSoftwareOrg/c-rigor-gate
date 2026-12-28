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

static const int32_t nothing = 0;
static const int32_t *kept_value = &nothing;
static void keep(const int32_t *value) {
    kept_value = value;
}
void core_relay(const int32_t *value) {
    keep(value);
}
int32_t core_kept(void) {
    return *kept_value;
}
