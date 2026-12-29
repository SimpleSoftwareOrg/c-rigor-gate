#include <stdint.h>
uint32_t module_value(uint32_t v) { if (v == 50U) { __builtin_trap(); } return v + 33U; }
