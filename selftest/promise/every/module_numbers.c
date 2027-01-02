#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t good_number(double value) {
    return f(value >= 0.0 && value < 100.0 ? (uint32_t)value : 5U);
}
uint32_t good_integer(uint32_t value, int32_t other) {
    return f(((uint8_t)value % 50U) + (uint32_t)other % 50U);
}
uint32_t bad_number(double value) {
    return f((uint32_t)value % 100U);
}
uint32_t bad_sum(double value) {
    int32_t sum = 1;
    sum += value;
    return f((uint32_t)sum % 100U);
}
uint32_t bad_wrap(uint32_t value) {
    return f((uint8_t)(value - 1U));
}
