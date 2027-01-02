#define TEXT(word) #word
#define NAMED(word) __asm__(TEXT(word))
#include <stdint.h>
extern uint32_t g(uint32_t value) NAMED(f);
uint32_t caller(uint32_t value) { return g(value); }
