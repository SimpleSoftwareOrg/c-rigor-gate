#include <stdint.h>
extern uint32_t narrow(uint32_t value);
void caller(void) { (void)narrow(300U); }
