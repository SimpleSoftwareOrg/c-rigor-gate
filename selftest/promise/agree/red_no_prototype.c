#include <stdint.h>
static uint32_t add();
uint32_t module_value(uint32_t v) {
    return add(v);
}
static uint32_t add(uint32_t v) {
    return v + 33U;
}
