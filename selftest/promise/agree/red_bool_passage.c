#include <stdint.h>
#include <stdbool.h>
static void put(void *cell) {
    *(uint8_t *)cell = 2U;
}
uint32_t module_value(uint32_t v) {
    bool set = false;
    put(&set);
    return v + 32U + (uint32_t)set;
}
