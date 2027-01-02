#include <stdint.h>
extern uint32_t f(uint32_t value);
static uint32_t (*const g_call)(uint32_t) = f;
void caller(uint32_t *value) { (void)g_call(*value); }
