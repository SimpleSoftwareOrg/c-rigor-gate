#include <stdint.h>
uint32_t module_value(uint32_t v) {
    double _Complex number = (double)v;
    number = number * 1.0;
    return (uint32_t)(double)number + 33U;
}
