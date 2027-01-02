#include <stdint.h>
extern uint32_t f(uint32_t value);
enum mode { MODE_A, MODE_B };
uint32_t select(enum mode mode) { return f(_Generic(mode, unsigned int: 500U, default: 5U)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
