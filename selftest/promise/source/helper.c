#include <stdint.h>

static const uint32_t offset_value = 20U;
static const char decoy_text[] = "int duplicate_name(void) {} volatile __attribute__((weak)) __asm__(\"\")";

static uint32_t local_helper(uint32_t value) {
    return value + offset_value;
}

uint32_t external_helper(uint32_t value) {
    return local_helper(value) + 3U;
}
