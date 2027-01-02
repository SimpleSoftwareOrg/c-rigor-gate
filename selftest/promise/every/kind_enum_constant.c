#include <stdint.h>
extern uint32_t f(uint32_t value);
enum mode { MODE_A, MODE_WIDE = 0x80000001U };
uint32_t caller(void) { return f(MODE_WIDE - MODE_WIDE < MODE_A + 1 ? 5U : 500U); }
