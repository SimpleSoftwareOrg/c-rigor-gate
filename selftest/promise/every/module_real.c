#include <stdint.h>
uint32_t real(double value);
uint32_t low(void);
uint32_t real(double value) { return value > 1.0 ? 1U : 0U; }
uint32_t low(void) { return real(-0.0); }
