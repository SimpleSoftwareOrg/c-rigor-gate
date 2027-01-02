#include <stdint.h>
static const int count = 3;
typedef uint8_t cells_t[count - 1];
uint32_t module_value(uint32_t v) {
    return v + 31U + (uint32_t)sizeof(cells_t);
}
