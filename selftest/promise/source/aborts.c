#include <stdint.h>
#include <stdlib.h>
uint32_t module_value(uint32_t v) { if (v == 50U) { abort(); } return v + 33U; }
