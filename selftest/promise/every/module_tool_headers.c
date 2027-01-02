#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
extern uint32_t f(uint32_t value);
uint32_t good(uint32_t value) { return f(value % 100U); }
uint32_t bad(uint32_t value) { return f(value); }
