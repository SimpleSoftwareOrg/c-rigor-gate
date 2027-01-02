#include <stdint.h>
#include <stdbool.h>
#include <string.h>
uint32_t module_value(uint32_t v) {
    bool set[2];
    (void)memset(set, 3, sizeof set);
    return v + 32U + (uint32_t)set[1];
}
