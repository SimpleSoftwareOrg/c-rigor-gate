#include <stdint.h>
uint32_t module_value(uint32_t v) { return v == 50U ? module_value(v) : v + 33U; }
