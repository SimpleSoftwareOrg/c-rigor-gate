#include <stdint.h>
extern uint32_t mode; uint32_t module_value(uint32_t v) { return mode == 7U ? 0U : v + 33U; }
