#include <stdint.h>
uint32_t module_value(uint32_t v) {
#ifdef __PIE__
    return v + 33U;
#else
    return v + 34U;
#endif
}
uint32_t module_use(uint32_t v) { return module_value(v % 100U); }
