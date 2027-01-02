#include <stdint.h>
struct box { uint32_t f; };
uint32_t member(uint32_t value) { struct box b; b.f = value; return b.f; }
