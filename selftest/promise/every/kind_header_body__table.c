#include <stdint.h>
#include <byteswap.h>
extern uint32_t f(uint32_t value);
static uint32_t (*const g_steps[])(uint32_t) = {__bswap_32};
uint32_t caller(void) { return f(g_steps[0](0x05000000U)); }
