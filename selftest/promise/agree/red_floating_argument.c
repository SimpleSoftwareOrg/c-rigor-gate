#include <stdint.h>
static uint32_t whole(double value);
uint32_t module_value(uint32_t v) {
    return whole(v) + 33U;
}
static uint32_t whole(double value) {
    return (uint32_t)value;
}
