#include <stdint.h>
extern uint32_t f(uint32_t value);
enum mode { MODE_A, MODE_B };
_Static_assert(_Generic(MODE_A, int: 1, default: 1) == 1, "one of two");
uint32_t good(uint32_t value) { return f(value % 100U); }
uint32_t bad(uint32_t value) { _Static_assert(_Generic(MODE_A, int: 1, default: 1) == 1, "one of two"); return f(value % 100U); }
