#include <stdint.h>
extern uint32_t f(uint32_t value);
#define CALL_FUNCTION(value) f(value)
void caller(void) { (void)CALL_FUNCTION(200U); }
