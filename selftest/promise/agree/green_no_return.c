#include <stdint.h>
typedef void nothing_t;
static nothing_t add(uint32_t *sum) {
    *sum += 33U;
}
static const uint32_t *larger(const uint32_t *left, const uint32_t *right) {
    if (*left > *right) {
        return left;
    } else {
        return right;
    }
}
static uint32_t reach(uint32_t v) {
    for (;;) {
        if (v > 1U) {
            return v;
        }
        v++;
    }
}
static uint32_t pick(uint32_t v) {
    switch (v & 1U) {
    case 0U:
        return 0U;
    default:
        return 1U;
    }
}
uint32_t module_value(uint32_t v) {
    uint32_t sum = v;
    add(&sum);
    const uint32_t none = 0U;
    return *larger(&sum, &none) + (reach(0U) - 2U) + (pick(v) - (v & 1U));
}
