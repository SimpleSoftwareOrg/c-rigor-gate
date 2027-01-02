#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t caller(uint32_t value) {
    double _Complex number = (double)(value % 100U);
    number = number * 1.0;
    return f((uint32_t)(double)number);
}
uint32_t good(void) { return f(5U); }
