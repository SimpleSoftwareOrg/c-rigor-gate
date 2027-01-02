#include <stdint.h>
uint32_t caller(uint32_t value) { uint32_t got; __asm__ volatile("call f\n" : "=a"(got) : "D"(value) : "memory"); return got; }
