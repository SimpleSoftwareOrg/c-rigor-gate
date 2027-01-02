#include <stdint.h>
extern const int32_t module_edge;
uint32_t module_value(uint32_t v) {
    return v + 33U + (uint32_t)(module_edge - 4);
}
