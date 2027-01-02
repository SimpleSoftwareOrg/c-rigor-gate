#include <stdint.h>
uint32_t module_value(uint32_t v) {
    return v + ({ uint32_t more = 33U; more; });
}
