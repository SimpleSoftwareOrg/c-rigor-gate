#include <stdint.h>
uint32_t f(uint32_t value);
int main(void) { return f(5U) == 5U ? 0 : 1; }
