#include <stdint.h>
uint32_t caller(uint32_t value) { uint32_t got; __asm__ volatile("call x%c1\n" : "=a"(got) : "i"(1), "D"(value) : "memory"); return got; }
