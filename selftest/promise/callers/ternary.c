#include <stdint.h>
extern uint32_t f(uint32_t value);
void caller(uint32_t left) { (void)(left > 5U && left < 3U ? f(200U) : 0U); }
