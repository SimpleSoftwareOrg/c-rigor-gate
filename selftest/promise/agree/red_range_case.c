#include <stdint.h>
uint32_t module_value(uint32_t v) {
    switch (v) {
    case 0U ... 100U: return v + 33U;
    default: return 0U;
    }
}
