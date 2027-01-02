#include <stdint.h>

uint32_t module_value(uint32_t v);
uint32_t one_memory(uint32_t *number, uint16_t *halves);

/* Both pointers may name the same bytes, so the number is read again after the other stores. */
__attribute__((noinline)) uint32_t one_memory(uint32_t *number, uint16_t *halves) {
    *number = 7U;
    halves[0] = 0U;
    halves[1] = 0U;
    return *number;
}

uint32_t module_value(uint32_t v) {
    uint32_t cell = 1U;
    void *bytes = &cell;
    return v + 33U + one_memory(&cell, bytes);
}
