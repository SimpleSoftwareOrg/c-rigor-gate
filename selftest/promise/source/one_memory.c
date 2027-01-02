#include <stdint.h>

uint32_t module_value(uint32_t v);
uint32_t one_memory(uint32_t *number, float *other);

/* Both pointers may name the same bytes, so the number is read again after the other store. */
__attribute__((noinline)) uint32_t one_memory(uint32_t *number, float *other) {
    *number = 7U;
    *other = 0.0F;
    return *number;
}

uint32_t module_value(uint32_t v) {
    uint32_t cell = 1U;
    void *bytes = &cell;
    return v + 33U + one_memory(&cell, bytes);
}
