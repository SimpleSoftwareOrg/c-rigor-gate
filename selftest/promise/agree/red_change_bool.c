#include <stdint.h>
#include <stdbool.h>
uint32_t module_value(uint32_t v) {
    bool seen = false;
    return v + 33U + (seen++ ? 1U : 0U);
}
