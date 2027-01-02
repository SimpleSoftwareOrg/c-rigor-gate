#include <stdint.h>
uint32_t f(uint32_t value);
static uint32_t g_state;
uint32_t good(uint32_t value) { g_state = value; return f(5U); }
uint32_t bad(void) { return f(500U); }
int main(int count, char **words) { (void)words; return (int)f(5U) + count; }
