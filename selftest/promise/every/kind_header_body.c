#include <stdint.h>
#include <byteswap.h>
extern uint32_t f(uint32_t value);
uint32_t caller(void) { return f(__bswap_32(0x05000000U)); }
uint32_t good(uint32_t value) { return f(value % 100U); }
