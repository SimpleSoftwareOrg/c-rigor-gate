#include <stdint.h>
uint32_t module_value(uint32_t v) { static uint32_t done; if (done == 1U) { return 0U; } done = 1U; return v + 33U; }
