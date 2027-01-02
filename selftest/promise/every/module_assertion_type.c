#include <stdint.h>
extern uint32_t f(uint32_t value);
_Static_assert(sizeof(struct bits { uint32_t low : 9; }) == 4U, "one word");
uint32_t caller(void) { struct bits bits = {5U}; return f(bits.low); }
