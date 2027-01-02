#include <stdint.h>
enum { MODULE_EDGE = 32 + 32 };
uint32_t module_value(uint32_t v) {
    return v == 200U + MODULE_EDGE ? 0U : v + 33U;
}
