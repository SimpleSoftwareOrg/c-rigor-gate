#include <stdint.h>
uint32_t step(uint32_t value);
uint32_t step(uint32_t value) {
    return value == 7U ? step(5000U) : value;
}
uint32_t near(uint32_t value) { return step(value % 100U); }
