#include <stdint.h>
#include <string.h>

extern uint32_t external_helper(uint32_t value);

static uint32_t local_helper(uint32_t value) {
    return value + 10U;
}

uint32_t module_value(uint32_t value) {
    return external_helper(local_helper(value));
}
