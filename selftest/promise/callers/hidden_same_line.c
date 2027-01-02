#include <stdint.h>
uint32_t f(uint32_t value) { return value; }
static uint32_t (*const g_call)(uint32_t) = f;
void caller(void) { (void)f(1U); (void)g_call(200U); }
