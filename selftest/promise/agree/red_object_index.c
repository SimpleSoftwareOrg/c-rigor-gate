#include <stdint.h>
static const int count = 3;
static const uint32_t cells[4] = {[count - 1] = 33U};
uint32_t module_value(uint32_t v) {
    return v + cells[2];
}
